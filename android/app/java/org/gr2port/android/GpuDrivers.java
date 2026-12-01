// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.content.Context;
import android.net.Uri;
import android.os.Build;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;
import java.util.regex.Pattern;
import java.util.zip.CheckedInputStream;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import org.json.JSONException;
import org.json.JSONObject;

final class GpuDrivers {
    private static final String TAG = "GR2portDriver";
    private static final long MAX_DRIVER_BYTES = 256L << 20;
    private static final int MAX_METADATA_BYTES = 64 << 10;
    private static final Pattern LIBRARY_NAME = Pattern.compile("[A-Za-z0-9][A-Za-z0-9._+-]*\\.so");
    private static final Pattern DIRECTORY_NAME = Pattern.compile("driver-[0-9]+");
    private static final Choice SYSTEM = new Choice("system", "System Vulkan", null);
    private static File runningDirectory;

    static final class Choice {
        final String id;
        final String label;
        final File library;

        Choice(String id, String label, File library) {
            this.id = id;
            this.label = label;
            this.library = library;
        }
    }

    static boolean supportsCustomDrivers(Context context) {
        File hooks = new File(context.getApplicationInfo().nativeLibraryDir);
        return new File(hooks, "libmain_hook.so").isFile() &&
                new File(hooks, "libhook_impl.so").isFile();
    }

    static synchronized List<Choice> choices(Context context) {
        return choices(context, readSettings(context));
    }

    static synchronized Choice selected(Context context) {
        Properties settings = readSettings(context);
        List<Choice> choices = choices(context, settings);
        String id = settings.getProperty("selected", "bundled");
        for (Choice choice : choices) {
            if (choice.id.equals(id)) return choice;
        }
        return SYSTEM;
    }

    static synchronized void select(Context context, Choice choice) throws IOException {
        Properties settings = readSettings(context);
        if (choices(context, settings).stream().noneMatch(available -> available.id.equals(choice.id))) {
            throw new IOException("This driver is no longer available.");
        }
        settings.setProperty("selected", choice.id);
        saveSettings(context, settings);
    }

    static synchronized String[] nativeConfiguration(Context context) {
        Choice driver = selected(context);
        if (driver.library == null) return null;
        if (driver.id.equals("imported")) runningDirectory = driver.library.getParentFile();
        return new String[] {context.getApplicationInfo().nativeLibraryDir, driver.library.getPath()};
    }

    private static List<Choice> choices(Context context, Properties settings) {
        List<Choice> choices = new ArrayList<>();
        choices.add(SYSTEM);
        if (!supportsCustomDrivers(context)) return choices;

        File bundled = new File(context.getApplicationInfo().nativeLibraryDir, "libvulkan_freedreno.so");
        if (bundled.isFile()) choices.add(new Choice("bundled", "Bundled Turnip", bundled));
        String directory = settings.getProperty("directory", "");
        String library = settings.getProperty("library", "");
        if (DIRECTORY_NAME.matcher(directory).matches() && LIBRARY_NAME.matcher(library).matches()) {
            File file = new File(new File(root(context), directory), library);
            if (file.isFile()) {
                choices.add(new Choice("imported", settings.getProperty("label", library), file));
            }
        }
        return choices;
    }

    private static File root(Context context) {
        return new File(context.getNoBackupFilesDir(), "gpu-drivers");
    }

    private static Properties readSettings(Context context) {
        Properties settings = new Properties();
        File file = new File(root(context), "settings");
        if (file.isFile()) {
            try (InputStream input = Files.newInputStream(file.toPath())) {
                settings.load(input);
            } catch (IOException | IllegalArgumentException error) {
                Log.w(TAG, "Could not read driver settings", error);
                settings.clear();
            }
        }
        return settings;
    }

    private static void saveSettings(Context context, Properties settings) throws IOException {
        Path directory = Files.createDirectories(root(context).toPath());
        Path temp = Files.createTempFile(directory, "settings-", ".tmp");
        try {
            try (OutputStream output = Files.newOutputStream(temp)) {
                settings.store(output, null);
            }
            Files.move(temp, directory.resolve("settings"), StandardCopyOption.ATOMIC_MOVE,
                    StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(temp);
        }
    }

    static void importZip(Context context, Uri document) throws IOException, JSONException {
        if (!supportsCustomDrivers(context)) throw new IOException("This build uses System Vulkan only.");
        Path archivePath = Files.createTempFile(context.getCacheDir().toPath(), "gpu-driver-", ".zip");
        File staging = null;
        try {
            try (InputStream input = context.getContentResolver().openInputStream(document);
                    OutputStream output = Files.newOutputStream(archivePath)) {
                if (input == null) throw new IOException("Android could not open the ZIP.");
                copy(input, output, MAX_DRIVER_BYTES);
            }
            try (ZipFile archive = new ZipFile(archivePath.toFile())) {
                if (archive.size() > 512) throw new IOException("The ZIP has too many entries.");
                ZipEntry entry = archive.getEntry("meta.json");
                if (entry == null) throw new IOException("The ZIP needs a meta.json at its root.");
                JSONObject meta;
                try (CheckedInputStream input = new CheckedInputStream(archive.getInputStream(entry), new CRC32())) {
                    byte[] json = input.readNBytes(MAX_METADATA_BYTES + 1);
                    if (json.length > MAX_METADATA_BYTES) throw new IOException("meta.json is too large.");
                    verifyChecksum(entry, input);
                    meta = new JSONObject(new String(json, StandardCharsets.UTF_8));
                }
                int minApi = meta.has("minApi") ? meta.getInt("minApi") : 0;
                if (minApi > Build.VERSION.SDK_INT) {
                    throw new IOException("This driver requires Android API " + minApi + " or newer.");
                }
                String library = meta.getString("libraryName");
                if (!LIBRARY_NAME.matcher(library).matches() ||
                        (entry = archive.getEntry(library)) == null || entry.isDirectory()) {
                    throw new IOException("The ZIP is missing the library named in meta.json.");
                }
                Path directory = Files.createDirectories(root(context).toPath());
                staging = Files.createTempDirectory(directory, "driver-").toFile();
                File binary = new File(staging, library);
                try (CheckedInputStream input = new CheckedInputStream(archive.getInputStream(entry), new CRC32());
                        OutputStream output = Files.newOutputStream(binary.toPath())) {
                    copy(input, output, MAX_DRIVER_BYTES);
                    verifyChecksum(entry, input);
                }
                verifyLibrary(binary);
                String label = meta.optString("name", library) + " " + meta.optString("driverVersion");
                label = label.replaceAll("[\\p{Cc}\\p{Cf}]", " ").trim();
                if (label.isEmpty()) label = library;
                publish(context, staging, library, label.length() > 90 ? label.substring(0, 90) : label);
                staging = null;
            }
        } finally {
            if (staging != null) deleteDriver(staging);
            if (!archivePath.toFile().delete()) Log.w(TAG, "Could not remove temporary driver ZIP");
        }
    }

    private static synchronized void publish(Context context, File directory, String library, String label)
            throws IOException {
        Properties settings = new Properties();
        settings.setProperty("selected", "imported");
        settings.setProperty("directory", directory.getName());
        settings.setProperty("library", library);
        settings.setProperty("label", label);
        saveSettings(context, settings);
        File[] old = root(context).listFiles(file -> DIRECTORY_NAME.matcher(file.getName()).matches()
                && !file.equals(directory) && !file.equals(runningDirectory));
        if (old != null) {
            for (File file : old) deleteDriver(file);
        }
    }

    private static void deleteDriver(File directory) {
        File[] files = directory.listFiles();
        if (files != null) {
            for (File file : files) file.delete();
        }
        if (!directory.delete()) Log.w(TAG, "Could not remove unused driver directory");
    }

    private static void copy(InputStream input, OutputStream output, long limit) throws IOException {
        byte[] buffer = new byte[64 << 10];
        long total = 0;
        for (int size; (size = input.read(buffer)) != -1;) {
            total += size;
            if (total > limit) throw new IOException("The driver ZIP or library exceeds 256 MiB.");
            output.write(buffer, 0, size);
        }
    }

    private static void verifyChecksum(ZipEntry entry, CheckedInputStream input) throws IOException {
        if (entry.getCrc() != input.getChecksum().getValue()) {
            throw new IOException("The driver ZIP is damaged.");
        }
    }

    private static void verifyLibrary(File binary) throws IOException {
        final String invalidElf = "The driver must be an ARM64 shared library.";
        try (RandomAccessFile file = new RandomAccessFile(binary, "r")) {
            byte[] bytes = new byte[64];
            if (file.length() < bytes.length) throw new IOException(invalidElf);
            file.readFully(bytes);
            ByteBuffer elf = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
            if (elf.getInt(0) != 0x464c457f || bytes[4] != 2 || bytes[5] != 1 || bytes[6] != 1 ||
                    elf.getShort(16) != 3 || elf.getShort(18) != 183 || elf.getInt(20) != 1) {
                throw new IOException(invalidElf);
            }
            long offset = elf.getLong(32);
            int entries = Short.toUnsignedInt(elf.getShort(56));
            int entrySize = 56;
            if (elf.getShort(52) != bytes.length || elf.getShort(54) != entrySize ||
                    offset < bytes.length || offset > file.length() - (long) entries * entrySize) {
                throw new IOException(invalidElf);
            }
            long pageSize = Os.sysconf(OsConstants._SC_PAGESIZE);
            if (pageSize <= 0) pageSize = 4096;
            boolean loadable = false;
            file.seek(offset);
            for (int i = 0; i < entries; ++i) {
                file.readFully(bytes, 0, entrySize);
                if (elf.getInt(0) != 1) continue;
                long start = elf.getLong(8);
                long size = elf.getLong(32);
                long align = elf.getLong(48);
                if (start < 0 || size < 0 || start > file.length() - size || size > elf.getLong(40)) {
                    throw new IOException(invalidElf);
                }
                if (align < pageSize || (align & (align - 1)) != 0 ||
                        (elf.getLong(16) - start) % pageSize != 0) {
                    throw new IOException("The driver needs " + (pageSize >> 10) + " KiB ELF alignment on this device.");
                }
                loadable = true;
            }
            if (!loadable) throw new IOException(invalidElf);
        }
    }
}
