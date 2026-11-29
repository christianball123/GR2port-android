// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.content.Context;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.util.Log;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.FileVisitResult;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.concurrent.CancellationException;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class GameImport {
    private static final String TAG = "GR2portImport";
    private static final String INSTALLATION = "game-import";
    private static final int MIB = 1 << 20;
    private static final Pattern BYTES = Pattern.compile("Progress-bytes: (\\d+) (\\d+)");
    private static final Pattern CONTENT_ID = Pattern.compile("[A-Z0-9]{6}-(CUSA[0-9]{5})_[A-Z0-9]{2}-[A-Z0-9_]{16}");

    private final Context context;
    private final Uri base;
    private final Uri update;
    private final CancellationSignal cancelled = new CancellationSignal();
    private volatile Process extractor;
    volatile boolean finished;
    volatile boolean success;
    volatile String message = "Opening packages…";
    volatile int progress = -1;

    GameImport(Context context, Uri base, Uri update) {
        this.context = context;
        this.base = base;
        this.update = update;
    }

    static File gameDirectory(Context context) {
        File external = context.getExternalFilesDir(null);
        if (external != null) {
            File imported = new File(external, INSTALLATION);
            if (imported.isDirectory()) return imported;
        }
        return context.getExternalFilesDir("game");
    }

    static boolean canLaunch(Context context) {
        File internal = context.getFilesDir();
        if (new File(internal, "renderer-smoke").isFile()
                || new File(internal, "audio-smoke").isFile()) return true;
        File game = gameDirectory(context);
        if (game == null) return false;
        File[] entries = game.listFiles(file -> new File(file, "sce_sys/param.sfo").isFile()
                || (file.isFile() && file.getName().endsWith(".zar")));
        return entries != null && entries.length != 0;
    }

    void start() {
        new Thread(this::install, "GR2port-import").start();
    }

    void cancel() {
        cancelled.cancel();
        Process child = extractor;
        if (child != null) child.destroyForcibly();
    }

    private void install() {
        File staging = null;
        try {
            File external = context.getExternalFilesDir(null);
            if (external == null) throw new IOException("Android game storage is unavailable.");
            File tool = new File(context.getApplicationInfo().nativeLibraryDir, "libgr2_pkg_tool.so");
            if (!tool.canExecute()) throw new IOException("This APK is missing its PS4 package extractor.");

            staging = new File(external, ".game-import");
            deleteTree(staging.toPath());
            Files.createDirectory(staging.toPath());
            File game = new File(staging, "dump");
            Files.createDirectory(game.toPath());

            PackageInfo patch = extract(update, tool, staging, game, true, null);
            extract(base, tool, staging, game, false, patch.contentId);
            cancelled.throwIfCanceled();
            progress = -1;
            message = "Checking the extracted Gravity Rush 2 files…";
            String error = SetupActivity.checkImport(game);
            if (!error.isEmpty()) throw new IOException(error);
            cancelled.throwIfCanceled();
            Files.move(game.toPath(), new File(external, INSTALLATION).toPath(),
                    StandardCopyOption.ATOMIC_MOVE);
            success = true;
        } catch (CancellationException error) {
            message = "Import canceled.";
        } catch (IOException | RuntimeException | LinkageError error) {
            Log.w(TAG, "Game import failed", error);
            message = cancelled.isCanceled() ? "Import canceled." : error.getMessage();
            if (message == null || message.isEmpty()) message = "The game could not be imported.";
        } finally {
            if (staging != null) {
                try {
                    deleteTree(staging.toPath());
                } catch (IOException error) {
                    Log.w(TAG, "Could not remove temporary import files", error);
                }
            }
            finished = true;
        }
    }

    private PackageInfo extract(Uri source, File tool, File staging, File game, boolean patch,
                                String expectedContentId) throws IOException {
        String label = patch ? "1.11 update" : "base game";
        progress = -1;
        message = "Opening the " + label + " PKG…";
        File copy = new File(staging, "source.pkg");
        try (ParcelFileDescriptor descriptor = context.getContentResolver()
                .openFileDescriptor(source, "r", cancelled)) {
            if (descriptor == null) throw new IOException("Android could not open the " + label + " PKG.");
            File packageFile = new File("/proc/self/fd/" + descriptor.getFd());
            if (descriptor.getStatSize() < 0 || !isSeekable(packageFile)) {
                copyPackage(descriptor, copy, label);
                packageFile = copy;
            }

            PackageInfo info = readPackage(packageFile);
            if (!info.category.equals(patch ? "gp" : "gd")) {
                throw new IOException("Select the " + label + " PKG in its corresponding field.");
            }
            if (patch && !info.version.equals("01.11")) {
                throw new IOException("The update PKG must be Gravity Rush 2 version 1.11.");
            }
            if (expectedContentId != null && !expectedContentId.equals(info.contentId)) {
                throw new IOException("The base game and update PKGs must have matching content IDs.");
            }

            File output = patch ? new File(staging, "update") : game;
            if (patch) Files.createDirectory(output.toPath());
            runExtractor(tool, packageFile, output, label);
            if (patch) {
                Files.move(new File(output, info.titleId).toPath(),
                        new File(game, info.titleId + "-patch").toPath());
            }
            return info;
        } finally {
            Files.deleteIfExists(copy.toPath());
        }
    }

    private boolean isSeekable(File packageFile) {
        try (RandomAccessFile input = new RandomAccessFile(packageFile, "r")) {
            input.seek(0);
            return true;
        } catch (IOException error) {
            return false;
        }
    }

    private void copyPackage(ParcelFileDescriptor descriptor, File copy, String label) throws IOException {
        long size = descriptor.getStatSize();
        if (size > copy.getParentFile().getUsableSpace()) {
            throw new IOException("Free up space to read the " + label + " PKG from this file provider.");
        }
        message = "Copying the " + label + " PKG from the file provider…";
        try (ParcelFileDescriptor.AutoCloseInputStream input =
                     new ParcelFileDescriptor.AutoCloseInputStream(descriptor.dup());
             FileOutputStream output = new FileOutputStream(copy)) {
            byte[] buffer = new byte[MIB];
            long copied = 0;
            int length;
            while ((length = input.read(buffer)) != -1) {
                cancelled.throwIfCanceled();
                output.write(buffer, 0, length);
                copied += length;
                if (size > 0) progress = (int) (1000 * Math.min(copied, size) / size);
            }
        }
    }

    private void runExtractor(File tool, File source, File output, String label) throws IOException {
        cancelled.throwIfCanceled();
        message = "Extracting the " + label + " PKG…";
        progress = -1;
        ProcessBuilder command = new ProcessBuilder(tool.getPath(), "/proc/self/fd/0", output.getPath())
                .redirectInput(source).redirectErrorStream(true);
        command.environment().remove("LD_LIBRARY_PATH");
        command.environment().remove("LD_PRELOAD");
        Process process = command.start();
        extractor = process;
        try (BufferedReader lines = new BufferedReader(new InputStreamReader(process.getInputStream(),
                StandardCharsets.UTF_8))) {
            String diagnostic = null;
            String line;
            boolean checkedSpace = false;
            while ((line = lines.readLine()) != null) {
                cancelled.throwIfCanceled();
                Matcher bytes = BYTES.matcher(line);
                if (bytes.matches()) {
                    long done = Long.parseLong(bytes.group(1));
                    long total = Long.parseLong(bytes.group(2));
                    if (total > 0) {
                        if (!checkedSpace && total - done > output.getUsableSpace()) {
                            throw new IOException("Free up space to extract the " + label + " PKG.");
                        }
                        checkedSpace = true;
                        progress = (int) (1000 * Math.min(done, total) / total);
                    }
                } else if (line.startsWith("Extraction failed:") || line.startsWith("Failed to open PKG:")) {
                    diagnostic = line;
                }
            }
            cancelled.throwIfCanceled();
            if (process.waitFor() != 0) {
                Log.w(TAG, "Extractor failed for " + label + ": " + diagnostic);
                throw new IOException("Could not extract the " + label
                        + ". Select a complete PS4 FPKG from your dump.");
            }
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            throw new CancellationException();
        } finally {
            if (process.isAlive()) {
                process.destroyForcibly();
                try {
                    process.waitFor();
                } catch (InterruptedException error) {
                    Thread.currentThread().interrupt();
                }
            }
            extractor = null;
        }
    }

    private static PackageInfo readPackage(File source) throws IOException {
        try (RandomAccessFile input = new RandomAccessFile(source, "r")) {
            if (input.length() < 4096 || input.readInt() != 0x7f434e54) {
                throw new IOException("Select a PlayStation 4 PKG file.");
            }
            input.seek(0x10);
            int count = input.readInt();
            input.seek(0x18);
            long table = Integer.toUnsignedLong(input.readInt());
            input.seek(0x40);
            byte[] id = new byte[36];
            input.readFully(id);
            String contentId = new String(id, StandardCharsets.US_ASCII);
            Matcher content = CONTENT_ID.matcher(contentId);
            input.seek(0x430);
            long packageSize = input.readLong();
            if (!content.matches() || count <= 0 || count > 4096 || table < 4096
                    || packageSize > input.length() || packageSize < table + count * 32L) {
                throw new IOException("The PKG header is invalid or the file is incomplete.");
            }
            byte[] sfo = null;
            for (int index = 0; index < count; index++) {
                input.seek(table + 32L * index);
                int entry = input.readInt();
                input.skipBytes(12);
                long start = Integer.toUnsignedLong(input.readInt());
                int size = input.readInt();
                if (size < 0 || size > 64 * MIB || start + size > packageSize) {
                    throw new IOException("The PKG has an invalid metadata entry.");
                }
                if (entry == 0x1000) {
                    if (sfo != null || size < 20 || size > MIB) {
                        throw new IOException("The PKG has invalid game metadata.");
                    }
                    sfo = new byte[size];
                    input.seek(start);
                    input.readFully(sfo);
                }
            }
            return packageInfo(sfo, contentId, content.group(1));
        }
    }

    private static PackageInfo packageInfo(byte[] sfo, String contentId, String titleId) throws IOException {
        IOException invalid = new IOException("The PKG has invalid game metadata.");
        if (sfo == null) throw invalid;
        ByteBuffer data = ByteBuffer.wrap(sfo).order(ByteOrder.LITTLE_ENDIAN);
        int keys = data.getInt(8);
        int values = data.getInt(12);
        int count = data.getInt(16);
        if (data.getInt(0) != 0x46535000 || count <= 0 || 20L + 16L * count > keys
                || keys > values || values > sfo.length) throw invalid;
        String category = "";
        String version = "";
        String title = "";
        for (int i = 0; i < count; i++) {
            int entry = 20 + 16 * i;
            int key = keys + Short.toUnsignedInt(data.getShort(entry));
            int value = data.getInt(entry + 12);
            int size = data.getInt(entry + 4);
            if (key >= values || value < 0 || size < 0 || (long) values + value + size > sfo.length) {
                throw invalid;
            }
            String field = sfoString(sfo, key, values);
            if (field.equals("CATEGORY") || field.equals("APP_VER") || field.equals("TITLE_ID")) {
                String text = sfoString(sfo, values + value, values + value + size);
                switch (field) {
                    case "CATEGORY": category = text; break;
                    case "APP_VER": version = text; break;
                    case "TITLE_ID": title = text; break;
                }
            }
        }
        if (!titleId.equals(title)) throw invalid;
        return new PackageInfo(contentId, titleId, category, version);
    }

    private static String sfoString(byte[] data, int start, int limit) throws IOException {
        int end = start;
        while (end < limit && data[end] != 0) end++;
        if (end == limit) throw new IOException("The PKG has invalid game metadata.");
        return new String(data, start, end - start, StandardCharsets.UTF_8);
    }

    private static void deleteTree(Path root) throws IOException {
        if (!Files.exists(root, LinkOption.NOFOLLOW_LINKS)) return;
        Files.walkFileTree(root, new SimpleFileVisitor<Path>() {
            @Override
            public FileVisitResult visitFile(Path file, BasicFileAttributes attributes) throws IOException {
                Files.delete(file);
                return FileVisitResult.CONTINUE;
            }

            @Override
            public FileVisitResult postVisitDirectory(Path directory, IOException error) throws IOException {
                if (error != null) throw error;
                Files.delete(directory);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static final class PackageInfo {
        final String contentId;
        final String titleId;
        final String category;
        final String version;

        PackageInfo(String contentId, String titleId, String category, String version) {
            this.contentId = contentId;
            this.titleId = titleId;
            this.category = category;
            this.version = version;
        }
    }
}
