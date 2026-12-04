// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

// The Second Screen Companion for Linux AArch64 (ArmadaOS on the AYN Thor): a Qt port of the
// Android CompanionPresentation, with the same Map, Missions, Gear and Camera pages. The game starts
// it as "gr2port --thor-companion SOCKET" (through armada-run-bottom on ArmadaOS, which runs it on
// the lower screen's display) and it asks the game for its data over that socket.

#include "companion_qt.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QThreadPool>
#include <QTimer>
#include <QTouchEvent>
#include <QTransform>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>
#include <QFontMetrics>
#include <QResizeEvent>
#include <QColor>
#include <nlohmann/json.hpp>

#include "companion_protocol.h"

namespace Gr2Port::CompanionUi {

namespace {

using namespace Gr2Port::CompanionLink;
using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;

// ---- The link to the game -------------------------------------------------------------------

class Link {
public:
    explicit Link(const std::string& path) {
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (fd < 0 || path.size() >= sizeof(address.sun_path)) {
            Close();
            return;
        }
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) Close();
    }
    ~Link() {
        Close();
    }
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    bool Alive() const {
        return fd >= 0;
    }

    std::optional<Bytes> Call(Op op, const Writer& request = {}) {
        if (fd < 0) return std::nullopt;
        const std::uint32_t header[2]{static_cast<std::uint32_t>(op),
                                      static_cast<std::uint32_t>(request.data.size())};
        std::uint32_t size = 0;
        if (!WriteAll(fd, header, sizeof(header)) ||
            !WriteAll(fd, request.data.data(), request.data.size()) ||
            !ReadAll(fd, &size, sizeof(size)) || size > MaxMessage) {
            Close();
            return std::nullopt;
        }
        Bytes answer(size);
        if (!ReadAll(fd, answer.data(), answer.size())) {
            Close();
            return std::nullopt;
        }
        return answer;
    }

private:
    void Close() {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
    int fd = -1;
};

// ---- Lenient JSON reads, like Android's JSONObject.opt* ------------------------------------

std::string OptString(const Json& object, const std::string& key, const std::string& fallback = {}) {
    if (!object.is_object()) return fallback;
    const auto found = object.find(key);
    if (found == object.end() || found->is_null()) return fallback;
    if (found->is_string()) return found->get<std::string>();
    if (found->is_number_integer()) return std::to_string(found->get<std::int64_t>());
    return found->dump();
}

std::string OptString(const Json& array, size_t index) {
    if (!array.is_array() || index >= array.size() || array[index].is_null()) return {};
    const auto& value = array[index];
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<std::int64_t>());
    return value.dump();
}

double OptDouble(const Json& value, double fallback) {
    if (value.is_number()) return value.get<double>();
    if (value.is_string()) {
        try {
            return std::stod(value.get<std::string>());
        } catch (...) {
        }
    }
    return fallback;
}

int OptInt(const Json& value, int fallback) {
    if (value.is_number_integer()) return static_cast<int>(value.get<std::int64_t>());
    if (value.is_number()) return static_cast<int>(value.get<double>());
    if (value.is_string()) {
        try {
            return static_cast<int>(std::stod(value.get<std::string>()));
        } catch (...) {
        }
    }
    return fallback;
}

int OptInt(const Json& object, const std::string& key, int fallback = 0) {
    if (!object.is_object()) return fallback;
    const auto found = object.find(key);
    return found == object.end() ? fallback : OptInt(*found, fallback);
}

int OptIntAt(const Json& array, size_t index, int fallback) {
    if (!array.is_array() || index >= array.size()) return fallback;
    return OptInt(array[index], fallback);
}

bool OptBool(const Json& object, const std::string& key) {
    if (!object.is_object()) return false;
    const auto found = object.find(key);
    if (found == object.end()) return false;
    if (found->is_boolean()) return found->get<bool>();
    if (found->is_string()) return found->get<std::string>() == "true";
    return false;
}

const Json& OptObject(const Json& object, const std::string& key) {
    static const Json none;
    if (!object.is_object()) return none;
    const auto found = object.find(key);
    return found != object.end() && found->is_object() ? *found : none;
}

const Json& OptArray(const Json& object, const std::string& key) {
    static const Json none;
    if (!object.is_object()) return none;
    const auto found = object.find(key);
    return found != object.end() && found->is_array() ? *found : none;
}

bool Has(const Json& object, const std::string& key) {
    return object.is_object() && object.contains(key);
}

std::string Grouped(long long value) {
    std::string digits = std::to_string(value < 0 ? -value : value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(i, ",");
    return value < 0 ? "-" + digits : digits;
}

std::string Trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

QString Q(const std::string& text) {
    return QString::fromStdString(text);
}

// ---- Look ------------------------------------------------------------------------------------

constexpr int MAP_TAB = 0, MISSIONS_TAB = 1, GEAR_TAB = 2, CAMERA_TAB = 3;
const std::array<const char*, 4> TAB_LABELS{"Map", "Missions", "Gear", "Camera"};
const std::array<const char*, 4> TAB_SYMBOLS{"⟐", "☷", "◇", "▣"};
constexpr QRgb INK = 0xff111019, BAR = 0xff15121d, PANEL = 0xff191722, SELECTED = 0xff302137,
               PAPER = 0xfffff4dd, MUTED = 0xffc2b7cb, GOLD = 0xfff0ca79, EDGE = 0xff514355,
               CONTROL_EDGE = 0xff776681, PINK = 0xfff6529b;
constexpr int CAMERA = 5, HIDE = 6, ROLL = 8, CAPTURE = 9;
constexpr int MAP_LEFT = 10, MAP_RIGHT = 11, MAP_UP = 12, MAP_DOWN = 13, MAP_ZOOM_OUT = 14,
              MAP_ZOOM_IN = 15, MAP_SELECT = 16, MAP_BACK = 17, MAP_MENU = 18, MAP_WORLD = 19,
              MAP_CENTER = 20, MAP_FIND_OBJECTIVE = 21;
constexpr int STATE_CAMERA = 4, STATE_VIEWFINDER_HIDDEN = 8, STATE_BUSY = 16,
              STATE_NATIVE_MAP = 32, STATE_COMPANION_MAP = 64, STATE_WAYPOINT_SET = 128,
              STATE_MAP_WORLD = 256, STATE_MAP_FOLLOWING = 512, STATE_MAP_MENU = 1024,
              STATE_DISTRICT_READY = 2048;
constexpr qint64 MAP_TIMEOUT_MS = 3000, JOURNAL_INTERVAL_MS = 250, CAMERA_INTERVAL_MS = 1000;
const std::array<const char*, 3> SHAPES{"Circle", "Crescent", "Triangle"};
const std::array<const char*, 3> SHAPE_SYMBOLS{"○", "☾", "△"};
const std::array<const char*, 6> UPGRADE_KEYS{"Combat", "Dodge", "GravityKick", "Grab", "Slider", "SpecialAtk"};
const std::array<const char*, 6> UPGRADE_NAMES{"Fighting Skill", "Evasion", "Gravity Kick",
                                               "Stasis Field", "Gravity Slide", "Special Attacks"};
const std::array<const char*, 6> UPGRADE_DETAILS{
    "Ground attacks and combos", "Dodging enemy attacks", "Kicks while shifting gravity",
    "Grabbing and throwing objects", "Sliding under shifted gravity", "Attacks that use the special gauge"};
constexpr int ART_COLORS = 5, STONE_ART = 2, UPGRADE_ART = STONE_ART + 3 * ART_COLORS;
const std::regex MISSION_CODE{"^(eps|ep|sm|cm|dm)([0-9]+).*$"};

QString Color(QRgb color) {
    return QColor::fromRgba(color).name(QColor::HexRgb);
}

// ---- The Thor's lower screen -----------------------------------------------------------------

// ArmadaOS's armada-run-bottom names the lower screen's X display in this file.
bool LoadArmadaBottomEnv() {
    std::vector<std::string> paths;
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) {
        paths.push_back(std::string(runtime) + "/armada-bottom-env");
    }
    paths.push_back("/run/user/" + std::to_string(::getuid()) + "/armada-bottom-env");
    paths.push_back("/armada-bottom-env");
    for (const auto& path : paths) {
        std::ifstream in(path);
        if (!in) continue;
        std::string line;
        bool any = false;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (line.rfind("export ", 0) == 0) line.erase(0, 7);
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string value = line.substr(eq + 1);
            if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
                value.back() == value.front()) {
                value = value.substr(1, value.size() - 2);
            }
            ::setenv(line.substr(0, eq).c_str(), value.c_str(), 1);
            any = true;
        }
        if (any) return true;
    }
    return false;
}

// Gamescope (ArmadaOS Game Mode) shows the window with the Steam game id on the lower screen's
// base layer, above ArmadaLive. This is the id the Thor's other companions use.
class BottomClaim {
public:
    bool Load() {
        lib = ::dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        open_display = reinterpret_cast<OpenDisplay>(::dlsym(lib, "XOpenDisplay"));
        intern_atom = reinterpret_cast<InternAtom>(::dlsym(lib, "XInternAtom"));
        change_property = reinterpret_cast<ChangeProperty>(::dlsym(lib, "XChangeProperty"));
        raise_window = reinterpret_cast<RaiseWindow>(::dlsym(lib, "XRaiseWindow"));
        flush = reinterpret_cast<Flush>(::dlsym(lib, "XFlush"));
        if (!open_display || !intern_atom || !change_property || !raise_window || !flush) return false;
        display = open_display(nullptr);
        return display != nullptr;
    }
    void Claim(unsigned long window) {
        if (!display || !window) return;
        constexpr unsigned long XA_CARDINAL = 6;
        const std::uint32_t app_id = 852199u;
        const auto steam = intern_atom(display, "STEAM_GAME", 0);
        const auto base_layer = intern_atom(display, "GAMESCOPECTRL_BASELAYER_APPID", 0);
        change_property(display, window, steam, XA_CARDINAL, 32, 0,
                        reinterpret_cast<const unsigned char*>(&app_id), 1);
        if (base_layer) {
            change_property(display, window, base_layer, XA_CARDINAL, 32, 0,
                            reinterpret_cast<const unsigned char*>(&app_id), 1);
        }
        raise_window(display, window);
        flush(display);
    }

private:
    using XDisplay = void;
    using OpenDisplay = XDisplay* (*)(const char*);
    using InternAtom = unsigned long (*)(XDisplay*, const char*, int);
    using ChangeProperty = int (*)(XDisplay*, unsigned long, unsigned long, unsigned long, int, int,
                                   const unsigned char*, int);
    using RaiseWindow = int (*)(XDisplay*, unsigned long);
    using Flush = int (*)(XDisplay*);
    void* lib = nullptr;
    XDisplay* display = nullptr;
    OpenDisplay open_display{};
    InternAtom intern_atom{};
    ChangeProperty change_property{};
    RaiseWindow raise_window{};
    Flush flush{};
};

// ---- Widgets -----------------------------------------------------------------------------------

// A plain widget whose children are placed by a callback, for overlays on the map and camera.
class Overlay : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void()> place;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (place) place();
    }
};

class Companion;

// The game's own map, drawn from the frames the game renders for the companion.
class NativeMapView : public QWidget {
public:
    explicit NativeMapView(Companion& owner);
    void ShowFrame(QImage frame);
    void ClearFrame();
    void SetCropHeader(bool crop);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        FitFrame();
    }
    bool event(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void FitFrame();
    void EndDrag();
    bool Down(QPointF point);
    void Move(QPointF point);
    void Up(QPointF point);
    void Pinch(double span);

    Companion& owner;
    QImage image;
    QTransform placement;
    QRectF frame_bounds;
    float last_x = 0, last_y = 0, scale = 1, cropped_top = 0;
    double pinch_span = 0;
    bool single_touch = false, dragging = false, moved = false, crop_header = false,
         pinching = false;
};

struct HeaderGauge {
    QLabel* value{};
    QProgressBar* progress{};
    void Update(double current, double maximum, bool show_capacity) {
        const bool valid = std::isfinite(current) && std::isfinite(maximum) && current >= 0 && maximum > 0;
        const int percent = valid ? static_cast<int>(std::lround(std::min(1.0, current / maximum) * 100)) : 0;
        const QString shown = !valid ? QStringLiteral("—")
                              : show_capacity ? QString("%1/%2").arg(std::llround(current)).arg(std::llround(maximum))
                                              : QString("%1%").arg(percent);
        if (value->text() != shown) value->setText(shown);
        progress->setValue(percent);
    }
};

class Companion : public QWidget {
public:
    Companion(std::string socket_path, double scale, double width_dp);
    ~Companion() override;

    bool Action(int action) {
        const auto answer = link.Call(Op::Action, Writer{}.Put<std::int32_t>(action));
        return answer && !answer->empty() && (*answer)[0] != 0;
    }
    bool MapDrag(float x, float y, bool active) {
        const auto answer = link.Call(
            Op::MapDrag, Writer{}.Put(x).Put(y).Put<std::uint8_t>(active));
        return answer && !answer->empty() && (*answer)[0] != 0;
    }
    bool MapTap(float x, float y, float radius) {
        const auto answer = link.Call(Op::MapTap, Writer{}.Put(x).Put(y).Put(radius));
        return answer && !answer->empty() && (*answer)[0] != 0;
    }
    bool NativeMapVisible() const {
        return native_map_visible;
    }
    int Dp(double value) const {
        return static_cast<int>(std::lround(value * density));
    }

private:
    // Link helpers.
    template <typename T>
    std::optional<T> CallValue(Op op, const Writer& request = {}) {
        const auto answer = link.Call(op, request);
        if (!answer) {
            LinkLost();
            return std::nullopt;
        }
        Reader in{*answer};
        const T value = in.Get<T>();
        return in.Failed() ? std::nullopt : std::optional<T>{value};
    }
    std::optional<Bytes> CallBytes(Op op, const Writer& request = {}) {
        const auto answer = link.Call(op, request);
        if (!answer) {
            LinkLost();
            return std::nullopt;
        }
        Reader in{*answer};
        auto bytes = in.GetBytes();
        return in.Failed() ? std::nullopt : std::optional<Bytes>{std::move(bytes)};
    }
    void CallVoid(Op op, const Writer& request) {
        if (!link.Call(op, request)) LinkLost();
    }
    void LinkLost() {
        if (lost) return;
        lost = true;
        std::fprintf(stderr, "companion: the game closed the link\n");
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    }
    void SetMapRequested(bool requested) {
        CallVoid(Op::SetMapRequested, Writer{}.Put<std::uint8_t>(requested));
    }

    // Layout helpers.
    bool Compact() const {
        return width_dp < 428;
    }
    QFont Font(int size, int weight = QFont::Normal, bool italic = false) const {
        QFont font = base_font;
        font.setPixelSize(std::max(1, Dp(size)));
        font.setWeight(static_cast<QFont::Weight>(weight));
        font.setItalic(italic);
        return font;
    }
    QWidget* Column(QVBoxLayout** layout_out, QWidget* parent = nullptr) {
        auto* widget = new QWidget(parent);
        auto* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        *layout_out = layout;
        return widget;
    }
    QWidget* Row(QHBoxLayout** layout_out, QWidget* parent = nullptr) {
        auto* widget = new QWidget(parent);
        auto* layout = new QHBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        *layout_out = layout;
        return widget;
    }
    void Rule(QBoxLayout* layout) {
        auto* line = new QFrame;
        line->setFixedHeight(std::max(1, Dp(1)));
        line->setStyleSheet(QString("background:%1;border:none;").arg(Color(EDGE)));
        layout->addWidget(line);
    }
    void Append(QBoxLayout* layout, QWidget* child, int top) {
        layout->addSpacing(Dp(top));
        layout->addWidget(child);
    }
    QLabel* Label(const QString& text, int size, QRgb color) {
        auto* view = new QLabel(text);
        view->setWordWrap(true);
        view->setFont(Font(size));
        view->setStyleSheet(QString("color:%1;background:transparent;padding:%2px 0;")
                                .arg(Color(color))
                                .arg(Dp(2)));
        view->setAttribute(Qt::WA_TransparentForMouseEvents);
        return view;
    }
    QLabel* Heading(const QString& text, int size) {
        auto* view = Label(text, size, PAPER);
        view->setFont(Font(size, size >= 24 ? QFont::Black : QFont::Medium));
        return view;
    }
    QLabel* OverlayLabel(const QString& text, int size, QRgb color) {
        auto* view = new QLabel(text);
        view->setFont(Font(size));
        view->setStyleSheet(QString("color:%1;background:%2;border:%3px solid %4;border-radius:%5px;"
                                    "padding:%6px %7px;")
                                .arg(Color(color), Color(INK))
                                .arg(color == GOLD ? std::max(1, Dp(1)) : 0)
                                .arg(Color(color == GOLD ? GOLD : INK))
                                .arg(Dp(5))
                                .arg(Dp(4))
                                .arg(Dp(8)));
        view->setAttribute(Qt::WA_TransparentForMouseEvents);
        return view;
    }
    QPushButton* Button(const QString& text, std::function<void()> action) {
        auto* view = new QPushButton(text);
        view->setFont(Font(14, QFont::Medium));
        view->setMinimumSize(Dp(48), Dp(48));
        view->setFocusPolicy(Qt::NoFocus);
        StyleButton(view, false);
        QObject::connect(view, &QPushButton::clicked, this, [action = std::move(action)] { action(); });
        return view;
    }
    void StyleButton(QPushButton* button, bool primary, bool padded = true) {
        const QRgb fill = primary ? GOLD : PANEL;
        button->setStyleSheet(
            QString("QPushButton{background:%1;border:%2px solid %3;border-radius:%4px;color:%5;"
                    "padding:%6px %7px;}"
                    "QPushButton:pressed{background:%8;border-color:%9;}"
                    "QPushButton:disabled{color:%10;}")
                .arg(Color(fill))
                .arg(std::max(1, Dp(1)))
                .arg(Color(primary ? GOLD : CONTROL_EDGE))
                .arg(Dp(6))
                .arg(Color(primary ? INK : PAPER))
                .arg(padded ? Dp(4) : 0)
                .arg(padded ? Dp(10) : 0)
                .arg(Color(primary ? PAPER : SELECTED), Color(GOLD), Color(primary ? INK : MUTED)));
    }
    // A button holding a rich-text label, for the tabs and the gear rows.
    QPushButton* RichButton(QLabel** label_out, QLabel** icon_out, std::function<void()> action) {
        auto* button = new QPushButton;
        button->setFocusPolicy(Qt::NoFocus);
        auto* layout = new QHBoxLayout(button);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(Dp(8));
        if (icon_out) {
            auto* icon = new QLabel;
            icon->setAttribute(Qt::WA_TransparentForMouseEvents);
            icon->setStyleSheet("background:transparent;");
            icon->setFixedSize(Dp(24), Dp(24));
            icon->hide();
            layout->addWidget(icon);
            *icon_out = icon;
        }
        auto* label = new QLabel;
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setTextFormat(Qt::RichText);
        label->setWordWrap(true);
        label->setStyleSheet("background:transparent;");
        layout->addWidget(label, 1);
        *label_out = label;
        QObject::connect(button, &QPushButton::clicked, this, [action = std::move(action)] { action(); });
        return button;
    }
    static void SetText(QLabel* view, const QString& value) {
        if (view->text() != value) view->setText(value);
    }
    static void SetText(QPushButton* view, const QString& value) {
        if (view->text() != value) view->setText(value);
    }
    static QString Escape(const QString& text) {
        return text.toHtmlEscaped();
    }

    // Building.
    void CreateHeader();
    void CreateMapPanel();
    QPushButton* MapControl(QVBoxLayout* controls, const QString& glyph, int action);
    void ShowPage(int index);
    void StyleTab(int index, bool selected);

    // Behavior, as in CompanionPresentation.
    void Poll();
    bool HasState(int flag) const {
        return game_state >= 0 && (game_state & flag) != 0;
    }
    void UpdateMapFrameState();
    void UpdateMapHeader();
    void MapAction(int action) {
        if (native_map_visible && game_state >= 0) Action(action);
    }
    void ShowObjective();
    void PollMapObjective(qint64 now);
    void SetNativeMapVisible(bool visible);
    void PollNativeMap(qint64 now);
    void UpdateState();
    void UpdateMetrics(const std::optional<std::string>& payload);
    void UpdateHeaderGems();
    std::string AreaCode() const;
    std::string AreaName() const;
    std::string RegionName() const;
    std::string DistrictSubtitle(const std::string& region) const;
    void UpdateJournal(const std::optional<std::string>& payload);
    bool JournalChanged(const Json& previous, std::initializer_list<const char*> keys) const;
    static std::string MissionGroup(const std::string& code);
    std::vector<std::string> ReadyMissions() const;
    std::string MissionKind(const std::string& code) const;
    std::string MissionLabel(const std::string& code) const;
    void UpdateMapMission();
    void UpdateJournalStatus();
    void RenderLiveJournal();
    void RenderMissions();
    void AppendReadyMission(const std::string& id);
    void RequestMissionWaypoint(const std::string& mission, bool clear);
    void PollMissionWaypoint(qint64 now);
    void RenderGear();
    void SelectGear(bool upgrades);
    void RenderTalismans();
    std::string TalismanName(const Json& item) const;
    void RenderTalismanSkills(QVBoxLayout* detail, const Json& skills);
    void RenderUpgrades();
    QWidget* DetailLayout(QWidget* list, QWidget* detail);
    QWidget* DetailPanel(QVBoxLayout** layout);
    QPushButton* GearRow(const QString& name, const QString& meta, const QPixmap* art,
                         const QString& symbol, bool selected, std::function<void()> action);
    const QPixmap* Art(int index) const {
        return index < static_cast<int>(gear_art.size()) && !gear_art[index].isNull() ? &gear_art[index]
                                                                                       : nullptr;
    }
    void RenderCamera();
    void UpdateCameraControls();
    void Send(int action, const QString& message);
    void PollCamera(qint64 now);
    void LoadPageAssets(qint64 now);
    template <typename Result>
    void InBackground(std::function<Result(Link&)> work, std::function<void(Result)> done);
    std::string Number(const Json& source, const std::string& key) const {
        return Grouped(OptInt(source, key));
    }
    void ClearBody();

    std::string socket_path;
    Link link;
    bool lost = false;
    double density;
    double width_dp;
    QFont base_font;
    QElapsedTimer clock;
    QTimer poll_timer;

    std::array<QPushButton*, 4> tabs{};
    std::array<QLabel*, 4> tab_labels{};
    QWidget* map_panel{};
    QScrollArea* scroll{};
    QWidget* body{};
    QVBoxLayout* body_layout{};
    QVBoxLayout* live_journal{};
    QLabel *area_status{}, *map_region{}, *map_context{}, *map_mission{}, *map_objective{},
        *map_follow{}, *native_map_status{}, *waypoint_confirmation{}, *journal_status{},
        *gems_value{};
    HeaderGauge health_gauge, gravity_gauge, special_gauge;
    int live_gems = -1;
    std::optional<std::string> metric_payload;
    bool metric_payload_set = false;
    QPushButton *world_map_button{}, *quick_menu_button{}, *zoom_in_button{}, *zoom_out_button{},
        *center_map_button{}, *select_map_button{};
    NativeMapView* native_map_view{};
    Overlay* map_picture{};
    QLabel *camera_preview{}, *camera_preview_status{}, *camera_status{};
    QImage camera_image;
    QPushButton *camera_button{}, *hide_button{}, *roll_button{}, *capture_button{};
    int tab = MAP_TAB;
    int game_state = -1;
    bool native_map_visible = false;
    qint64 native_map_request = 0, native_map_request_time = 0, native_map_frame_time = 0;
    qint64 objective_until = 0;
    bool objective_returning = false;
    qint64 next_journal_sample = 0;
    qint64 camera_request = 0, camera_request_time = 0, next_camera_frame = 0;
    std::string area;
    Json journal = Json::object();
    std::string journal_payload = "{}";
    bool journal_live = false;
    std::string tracked_mission;
    std::string mission_waypoint_message;
    qint64 mission_waypoint_request = 0, mission_waypoint_until = 0;
    bool clearing_mission_waypoint = false;
    bool power_up = false;
    int selected_talisman = 0, selected_upgrade = 0;
    std::optional<Json> mission_text, skill_text;
    std::vector<QPixmap> gear_art;
    bool gear_art_loaded = false;
    bool mission_loading = false, skill_loading = false, art_loading = false;
    qint64 mission_retry = 0, skill_retry = 0, art_retry = 0;
};

// ---- NativeMapView -----------------------------------------------------------------------------

NativeMapView::NativeMapView(Companion& owner_) : owner{owner_} {
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void NativeMapView::ShowFrame(QImage frame) {
    const bool resized = image.isNull() || image.size() != frame.size();
    image = std::move(frame);
    if (resized) FitFrame();
    update();
}

void NativeMapView::ClearFrame() {
    EndDrag();
    image = QImage{};
    update();
}

void NativeMapView::SetCropHeader(bool crop) {
    if (crop_header == crop) return;
    crop_header = crop;
    FitFrame();
}

void NativeMapView::FitFrame() {
    if (image.isNull() || width() == 0 || height() == 0) return;
    const float frame_width = static_cast<float>(image.width());
    const float frame_height = static_cast<float>(image.height());
    // The companion's header replaces the district title drawn in the top of the native frame.
    const float trim = crop_header ? frame_height * .18f : 0;
    const float fit = std::min(1.25f * width() / frame_width, height() / (frame_height - trim));
    cropped_top = (height() - (frame_height - trim) * fit) / 2;
    placement = QTransform::fromScale(fit, fit) *
                QTransform::fromTranslate((width() - frame_width * fit) / 2, cropped_top - trim * fit);
    frame_bounds = placement.mapRect(QRectF(0, 0, frame_width, frame_height));
    update();
}

void NativeMapView::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), QColor::fromRgba(0xff09090f));
    if (image.isNull()) return;
    if (crop_header) painter.setClipRect(QRectF(0, cropped_top, width(), height() - cropped_top));
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setTransform(placement);
    painter.drawImage(0, 0, image);
}

void NativeMapView::EndDrag() {
    if (dragging) owner.MapDrag(0, 0, false);
    single_touch = false;
    dragging = false;
}

bool NativeMapView::Down(QPointF point) {
    if (!owner.NativeMapVisible() || image.isNull()) return false;
    if (!frame_bounds.contains(point)) return false;
    last_x = static_cast<float>(point.x());
    last_y = static_cast<float>(point.y());
    single_touch = true;
    moved = false;
    return true;
}

void NativeMapView::Move(QPointF point) {
    if (!single_touch || pinching) return;
    const float dx = static_cast<float>(point.x()) - last_x, dy = static_cast<float>(point.y()) - last_y;
    if (!dragging && std::hypot(dx, dy) < owner.Dp(8)) return;
    moved = true;
    const float frame_width = static_cast<float>(frame_bounds.width());
    dragging = owner.MapDrag(dx / frame_width, dy / frame_width, true);
    if (!dragging) {
        const int action = std::abs(dx) > std::abs(dy) ? (dx > 0 ? MAP_LEFT : MAP_RIGHT)
                                                       : (dy > 0 ? MAP_UP : MAP_DOWN);
        if (std::max(std::abs(dx), std::abs(dy)) < owner.Dp(12) || !owner.Action(action)) return;
    }
    last_x = static_cast<float>(point.x());
    last_y = static_cast<float>(point.y());
}

void NativeMapView::Up(QPointF point) {
    if (single_touch && !moved && frame_bounds.contains(point) &&
        std::hypot(point.x() - last_x, point.y() - last_y) < owner.Dp(8)) {
        const double frame_width = frame_bounds.width();
        owner.MapTap(static_cast<float>((point.x() - frame_bounds.center().x()) / frame_width),
                     static_cast<float>((point.y() - frame_bounds.center().y()) / frame_width),
                     static_cast<float>(owner.Dp(23) / frame_width));
    }
    EndDrag();
}

void NativeMapView::Pinch(double span) {
    if (pinch_span > 0 && span > 0) {
        scale *= static_cast<float>(span / pinch_span);
        if ((scale > 1.12f || scale < .89f) && owner.Action(scale > 1 ? MAP_ZOOM_IN : MAP_ZOOM_OUT)) {
            scale = 1;
        }
    }
    pinch_span = span;
}

bool NativeMapView::event(QEvent* event) {
    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel: {
        if (!owner.NativeMapVisible()) {
            EndDrag();
            pinching = false;
            event->ignore();
            return event->type() != QEvent::TouchBegin;
        }
        auto* touch = static_cast<QTouchEvent*>(event);
        const auto& points = touch->points();
        if (event->type() == QEvent::TouchCancel) {
            EndDrag();
            pinching = false;
            return true;
        }
        int held = 0;
        for (const auto& point : points) {
            if (point.state() != QEventPoint::Released) ++held;
        }
        if (held >= 2) {
            // Two fingers: pinch to zoom, as Android's ScaleGestureDetector.
            QPointF a, b;
            int found = 0;
            for (const auto& point : points) {
                if (point.state() == QEventPoint::Released) continue;
                (found++ == 0 ? a : b) = point.position();
                if (found == 2) break;
            }
            const double span = std::hypot(a.x() - b.x(), a.y() - b.y());
            if (!pinching) {
                EndDrag();
                pinching = true;
                scale = 1;
                pinch_span = span;
            } else {
                Pinch(span);
            }
            return true;
        }
        if (pinching) {
            // A finger lifted after a pinch ends this gesture, as ACTION_POINTER_UP does.
            if (held == 0) pinching = false;
            EndDrag();
            return true;
        }
        if (points.isEmpty()) return true;
        const auto& point = points.front();
        if (event->type() == QEvent::TouchBegin) {
            if (!Down(point.position())) {
                event->ignore();
                return false;
            }
        } else if (event->type() == QEvent::TouchEnd || point.state() == QEventPoint::Released) {
            Up(point.position());
        } else {
            Move(point.position());
        }
        return true;
    }
    default:
        return QWidget::event(event);
    }
}

void NativeMapView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) Down(event->position());
}

void NativeMapView::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) Move(event->position());
}

void NativeMapView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) Up(event->position());
}

void NativeMapView::wheelEvent(QWheelEvent* event) {
    if (!owner.NativeMapVisible() || event->angleDelta().y() == 0) return;
    owner.Action(event->angleDelta().y() > 0 ? MAP_ZOOM_IN : MAP_ZOOM_OUT);
}

// ---- Companion ---------------------------------------------------------------------------------


void Paint(QWidget* widget, const QString& name, const QString& style) {
    widget->setObjectName(name);
    widget->setAttribute(Qt::WA_StyledBackground);
    widget->setStyleSheet(QString("QWidget#%1{%2}").arg(name, style));
}

Companion::Companion(std::string socket_path_, double scale, double width)
    : socket_path{std::move(socket_path_)}, link{socket_path}, density{scale}, width_dp{width} {
    setWindowTitle("Gravity Rush 2 Companion");
    Paint(this, "root", QString("background:%1;").arg(Color(INK)));
    base_font = QApplication::font();
    clock.start();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    CreateHeader();
    Rule(root);

    QVBoxLayout* content_layout;
    auto* content = Column(&content_layout);
    root->addWidget(content, 1);
    CreateMapPanel();
    content_layout->addWidget(map_panel, 1);
    scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QString("QScrollArea{background:transparent;border:none;}"
                                  "QScrollBar:vertical{background:transparent;width:%1px;}"
                                  "QScrollBar::handle:vertical{background:%2;border-radius:%3px;}"
                                  "QScrollBar::add-line,QScrollBar::sub-line{height:0;}")
                              .arg(Dp(4))
                              .arg(Color(EDGE))
                              .arg(Dp(2)));
    scroll->viewport()->setAutoFillBackground(false);
    QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
    body = Column(&body_layout);
    Paint(body, "body",
          QString("background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #201c2c,stop:1 %1);")
              .arg(Color(INK)));
    const int padding = Dp(Compact() ? 16 : 24);
    body_layout->setContentsMargins(padding, Dp(16), padding, Dp(16));
    body_layout->setAlignment(Qt::AlignTop);
    scroll->setWidget(body);
    content_layout->addWidget(scroll, 1);

    Rule(root);
    QHBoxLayout* nav_layout;
    auto* nav = Row(&nav_layout);
    Paint(nav, "nav", QString("background:%1;").arg(Color(BAR)));
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i) {
        tabs[i] = RichButton(&tab_labels[i], nullptr, [this, i] { ShowPage(i); });
        tabs[i]->setMinimumHeight(Dp(54));
        tab_labels[i]->setAlignment(Qt::AlignCenter);
        tab_labels[i]->setFont(Font(13));
        nav_layout->addWidget(tabs[i], 1);
    }
    root->addWidget(nav);

    CallVoid(Op::SetActive, Writer{}.Put<std::uint8_t>(true));
    ShowPage(MAP_TAB);

    poll_timer.setSingleShot(true);
    QObject::connect(&poll_timer, &QTimer::timeout, this, [this] { Poll(); });
    poll_timer.start(0);
}

Companion::~Companion() {
    poll_timer.stop();
    if (!lost) {
        SetMapRequested(false);
        link.Call(Op::SetActive, Writer{}.Put<std::uint8_t>(false));
    }
}

void Companion::CreateHeader() {
    auto* root = static_cast<QVBoxLayout*>(layout());
    QHBoxLayout* brand_layout;
    auto* brand = Row(&brand_layout);
    Paint(brand, "brand", QString("background:%1;").arg(Color(BAR)));
    brand->setMinimumHeight(Dp(40));
    const int side = Dp(Compact() ? 8 : 16);
    brand_layout->setContentsMargins(side, Dp(4), side, Dp(4));
    brand_layout->setAlignment(Qt::AlignVCenter);
    if (!Compact()) {
        // The full title where it fits beside the gauges, else a short one, never a cut-off one.
        const QFont title_font = Font(15, QFont::Black, true);
        const int room = Dp(width_dp - 2 * 16 - 312 - 8);
        QString title = "◇  Gravity Rush 2";
        if (QFontMetrics(title_font).horizontalAdvance(title) > room) title = "◇  GR2";
        auto* name = Label(title, 15, PAPER);
        name->setFont(title_font);
        name->setWordWrap(false);
        name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        brand_layout->addWidget(name, 1);
    }
    const bool wrap = width_dp < 270;
    QHBoxLayout* primary_layout;
    auto* primary = Row(&primary_layout);
    QHBoxLayout* secondary_layout = primary_layout;
    QWidget* secondary = primary;
    if (wrap) secondary = Row(&secondary_layout);

    auto header_label = [this](const QString& text, int size, QRgb color, int weight) {
        auto* value = Label(text, size, color);
        value->setFont(Font(size, weight));
        value->setWordWrap(false);
        value->setStyleSheet(QString("color:%1;background:transparent;padding:0;").arg(Color(color)));
        return value;
    };
    auto stat = [&](QHBoxLayout* row, const QString& name) {
        QVBoxLayout* stat_layout;
        auto* widget = Column(&stat_layout);
        stat_layout->setContentsMargins(Dp(5), 0, Dp(5), 0);
        stat_layout->addWidget(header_label(name, 11, MUTED, QFont::Normal));
        row->addWidget(widget, 1);
        return stat_layout;
    };
    auto gauge = [&](QHBoxLayout* row, const QString& name, QRgb color, HeaderGauge& target) {
        auto* stat_layout = stat(row, name);
        target.value = header_label("—", 13, PAPER, QFont::Medium);
        stat_layout->addWidget(target.value);
        target.progress = new QProgressBar;
        target.progress->setRange(0, 100);
        target.progress->setTextVisible(false);
        target.progress->setFixedHeight(std::max(1, Dp(2)));
        target.progress->setStyleSheet(
            QString("QProgressBar{background:%1;border:none;}QProgressBar::chunk{background:%2;}")
                .arg(Color(EDGE), Color(color)));
        stat_layout->addSpacing(Dp(2));
        stat_layout->addWidget(target.progress);
        target.Update(-1, -1, false);
    };
    gauge(primary_layout, "Health", 0xffa8d48a, health_gauge);
    gauge(primary_layout, "Gravity", 0xff78ded6, gravity_gauge);
    gauge(secondary_layout, "Special", PINK, special_gauge);
    auto* wallet = stat(secondary_layout, "Gems");
    gems_value = header_label("—", 13, GOLD, QFont::Medium);
    wallet->addWidget(gems_value);
    QWidget* stats = primary;
    if (wrap) {
        QVBoxLayout* stats_layout;
        stats = Column(&stats_layout);
        stats_layout->addWidget(primary);
        stats_layout->addSpacing(Dp(4));
        stats_layout->addWidget(secondary);
    }
    if (Compact()) {
        brand_layout->addWidget(stats, 1);
    } else {
        stats->setFixedWidth(Dp(312));
        brand_layout->addWidget(stats);
    }
    UpdateHeaderGems();
    root->addWidget(brand);
}

QPushButton* Companion::MapControl(QVBoxLayout* controls, const QString& glyph, int action) {
    auto* control = Button(glyph, [this, action] { MapAction(action); });
    control->setFont(Font(21, QFont::Medium));
    StyleButton(control, false, false);
    control->setFixedSize(Dp(48), Dp(48));
    controls->addWidget(control);
    controls->addSpacing(Dp(5));
    return control;
}

void Companion::CreateMapPanel() {
    QVBoxLayout* panel;
    map_panel = Column(&panel);
    QHBoxLayout* header_layout;
    auto* header = Row(&header_layout);
    header_layout->setContentsMargins(Dp(16), Dp(5), Dp(9), Dp(5));
    header_layout->setAlignment(Qt::AlignVCenter);
    QVBoxLayout* titles_layout;
    auto* titles = Column(&titles_layout);
    area_status = Heading("Map", 27);
    titles_layout->addWidget(area_status);
    map_region = Label("", 12, MUTED);
    titles_layout->addWidget(map_region);
    header_layout->addWidget(titles, 1);
    world_map_button = Button("World", [this] {
        MapAction(HasState(STATE_MAP_WORLD) ? MAP_BACK : MAP_WORLD);
    });
    quick_menu_button = Button(Compact() ? "☰" : "☰  Quick menu", [this] {
        MapAction(HasState(STATE_MAP_MENU) ? MAP_BACK : MAP_MENU);
    });
    header_layout->addSpacing(Dp(5));
    header_layout->addWidget(world_map_button);
    header_layout->addSpacing(Dp(5));
    header_layout->addWidget(quick_menu_button);
    panel->addWidget(header);
    Rule(panel);

    map_picture = new Overlay;
    Paint(map_picture, "picture", "background:#09090f;");
    native_map_view = new NativeMapView(*this);
    native_map_view->setParent(map_picture);
    native_map_status = Label("Waiting for game data", 15, MUTED);
    native_map_status->setParent(map_picture);
    native_map_status->setAlignment(Qt::AlignCenter);
    native_map_status->setStyleSheet(
        QString("color:%1;background:%2;").arg(Color(MUTED), Color(INK)));
    QVBoxLayout* controls_layout;
    auto* controls = Column(&controls_layout, map_picture);
    zoom_in_button = MapControl(controls_layout, "+", MAP_ZOOM_IN);
    zoom_out_button = MapControl(controls_layout, "−", MAP_ZOOM_OUT);
    center_map_button = MapControl(controls_layout, "◎", MAP_CENTER);
    select_map_button = MapControl(controls_layout, "✓", MAP_SELECT);
    map_follow = OverlayLabel("", 12, PAPER);
    map_follow->setParent(map_picture);
    waypoint_confirmation = OverlayLabel("Waypoint set", 15, GOLD);
    waypoint_confirmation->setParent(map_picture);
    map_picture->place = [this, controls] {
        const QRect area = map_picture->rect();
        native_map_view->setGeometry(area);
        native_map_status->setGeometry(area);
        // The map buttons shrink to fit a short map, so Select stays on screen in the world map.
        const std::array buttons{zoom_in_button, zoom_out_button, center_map_button, select_map_button};
        const int shown = static_cast<int>(std::count_if(buttons.begin(), buttons.end(), [](QPushButton* button) {
            return !button->isHidden();
        }));
        const int fit = shown > 0 ? (area.height() - Dp(16)) / shown - Dp(5) : Dp(48);
        const int side = std::clamp(fit, std::min(Dp(30), Dp(48)), Dp(48));
        for (QPushButton* button : buttons) {
            button->setMinimumSize(side, side);
            button->setFixedSize(side, side);
        }
        controls->adjustSize();
        controls->move(area.width() - controls->width() - Dp(8), Dp(8));
        map_follow->adjustSize();
        map_follow->move(Dp(10), area.height() - map_follow->height() - Dp(10));
        waypoint_confirmation->adjustSize();
        waypoint_confirmation->move(area.width() - waypoint_confirmation->width() - Dp(10),
                                    area.height() - waypoint_confirmation->height() - Dp(10));
        controls->raise();
        map_follow->raise();
        waypoint_confirmation->raise();
    };
    panel->addWidget(map_picture, 1);
    Rule(panel);

    QHBoxLayout* strip_layout;
    auto* strip = Row(&strip_layout);
    Paint(strip, "strip", QString("background:%1;").arg(Color(BAR)));
    strip_layout->setContentsMargins(Dp(16), Dp(4), Dp(9), Dp(4));
    strip_layout->setAlignment(Qt::AlignVCenter);
    QVBoxLayout* context_layout;
    auto* context = Column(&context_layout);
    map_context = Label("", 12, GOLD);
    context_layout->addWidget(map_context);
    map_mission = Label("", 16, PAPER);
    map_mission->setFont(Font(16, QFont::Medium));
    map_mission->setMaximumHeight(QFontMetrics(map_mission->font()).lineSpacing() * 2 + Dp(4));
    context_layout->addWidget(map_mission);
    map_objective = Label("", 12, MUTED);
    map_objective->hide();
    context_layout->addWidget(map_objective);
    strip_layout->addWidget(context, 1);
    strip_layout->addSpacing(Dp(5));
    strip_layout->addWidget(Button("Mission details", [this] { ShowPage(MISSIONS_TAB); }));
    panel->addWidget(strip);
}

void Companion::Poll() {
    if (lost) return;
    const int previous_state = game_state;
    const qint64 now = clock.elapsed() + 1;
    const auto state = CallValue<std::int32_t>(Op::State);
    if (!state) return;
    game_state = *state;
    const bool map_open = tab == MAP_TAB && HasState(STATE_NATIVE_MAP);
    const bool keep_frame = tab == MAP_TAB && game_state >= 0 && native_map_frame_time != 0 &&
                            now - native_map_frame_time < MAP_TIMEOUT_MS;
    SetNativeMapVisible(map_open || keep_frame);
    if (tab == MAP_TAB) {
        UpdateMapFrameState();
        if (map_open) PollNativeMap(now);
        PollMapObjective(now);
    }
    if (now >= next_journal_sample) {
        next_journal_sample = now + JOURNAL_INTERVAL_MS;
        const auto journal_bytes = CallBytes(Op::Journal);
        if (lost) return;
        UpdateJournal(journal_bytes ? std::optional<std::string>{std::string(journal_bytes->begin(),
                                                                              journal_bytes->end())}
                                    : std::nullopt);
        std::optional<std::string> metrics;
        if (game_state >= 0) {
            if (const auto bytes = CallBytes(Op::Metrics)) metrics = std::string(bytes->begin(), bytes->end());
            if (lost) return;
        }
        UpdateMetrics(metrics);
        if (game_state >= 0) LoadPageAssets(now);
    }
    PollMissionWaypoint(now);
    if (lost) return;
    if (tab == CAMERA_TAB && game_state >= 0) PollCamera(now);
    if (lost) return;
    if (previous_state != game_state) UpdateState();
    poll_timer.start(native_map_visible ? 16 : 125);
}

void Companion::UpdateMapFrameState() {
    const bool world = HasState(STATE_MAP_WORLD);
    const bool in_menu = HasState(STATE_MAP_MENU);
    const bool has_frame = native_map_frame_time != 0;
    const bool controls = has_frame && HasState(STATE_NATIVE_MAP);
    if (controls || !has_frame) native_map_view->SetCropHeader(HasState(STATE_COMPANION_MAP) && !world);
    world_map_button->setEnabled(controls && !in_menu);
    quick_menu_button->setEnabled(controls && !world);
    zoom_in_button->setEnabled(controls && !in_menu);
    zoom_out_button->setEnabled(controls && !in_menu);
    center_map_button->setEnabled(controls && HasState(STATE_COMPANION_MAP) && !in_menu);
    select_map_button->setVisible(world);
    select_map_button->setEnabled(controls);
    waypoint_confirmation->setVisible(has_frame && HasState(STATE_WAYPOINT_SET));
    if (!has_frame) {
        SetText(native_map_status, game_state < 0 ? "Waiting for game data" : "Waiting for map frame");
    }
    if (map_picture->place) map_picture->place();
}

void Companion::UpdateMapHeader() {
    const bool world = HasState(STATE_MAP_WORLD);
    const bool in_menu = HasState(STATE_MAP_MENU);
    const std::string region = RegionName();
    SetText(area_status, Q(world ? "World map" : AreaName()));
    SetText(map_region, Q(world ? region : DistrictSubtitle(region)));
    map_region->setVisible(!map_region->text().isEmpty());
    SetText(world_map_button, world ? "District" : "World");
    SetText(quick_menu_button, Compact() ? (in_menu ? "×" : "☰")
                               : in_menu ? "Close menu" : "☰  Quick menu");
    if (!HasState(STATE_NATIVE_MAP) && native_map_frame_time != 0) return;
    const QString follow = world || in_menu || !HasState(STATE_DISTRICT_READY) ? QString()
                           : HasState(STATE_MAP_FOLLOWING) ? QString("Following Kat")
                                                           : QString("Browsing map");
    SetText(map_follow, follow);
    map_follow->setVisible(!follow.isEmpty() && native_map_frame_time != 0);
    if (map_picture->place) map_picture->place();
}

void Companion::ShowObjective() {
    ShowPage(MAP_TAB);
    objective_until = clock.elapsed() + 1 + MAP_TIMEOUT_MS;
    objective_returning = false;
}

void Companion::PollMapObjective(qint64 now) {
    if (objective_until == 0) return;
    if (now >= objective_until) {
        objective_until = 0;
    } else if (HasState(STATE_DISTRICT_READY) && Action(MAP_FIND_OBJECTIVE)) {
        objective_until = 0;
    } else if (!objective_returning && (HasState(STATE_MAP_WORLD) || HasState(STATE_MAP_MENU))) {
        objective_returning = Action(MAP_BACK);
    }
}

void Companion::SetNativeMapVisible(bool visible) {
    if (native_map_visible == visible) return;
    native_map_visible = visible;
    native_map_request = 0;
    native_map_frame_time = 0;
    native_map_view->ClearFrame();
    native_map_status->setVisible(true);
    UpdateMapFrameState();
    UpdateMapHeader();
}

void Companion::PollNativeMap(qint64 now) {
    if (native_map_frame_time != 0 && now - native_map_frame_time >= MAP_TIMEOUT_MS) {
        native_map_frame_time = 0;
        native_map_view->ClearFrame();
        native_map_status->setVisible(true);
        UpdateMapFrameState();
        UpdateMapHeader();
    }
    if (native_map_request != 0 && now - native_map_request_time >= 1000) native_map_request = 0;
    if (native_map_request == 0) {
        const auto request = CallValue<std::uint64_t>(Op::RequestMapFrame);
        native_map_request = request ? static_cast<qint64>(*request) : 0;
        native_map_request_time = now;
        if (native_map_request == 0) return;
    }
    const auto bytes = CallBytes(Op::MapFrame, Writer{}.Put<std::uint64_t>(native_map_request));
    if (!bytes || bytes->size() < 8) return;
    std::uint32_t extent[2];
    std::memcpy(extent, bytes->data(), sizeof(extent));
    const std::uint64_t pixels = std::uint64_t{extent[0]} * extent[1] * 4;
    if (extent[0] == 0 || extent[1] == 0 || pixels != bytes->size() - 8) return;
    QImage frame = QImage(bytes->data() + 8, static_cast<int>(extent[0]), static_cast<int>(extent[1]),
                          static_cast<qsizetype>(extent[0]) * 4, QImage::Format_RGBA8888)
                       .copy();
    native_map_request = 0;
    const bool first = native_map_frame_time == 0;
    native_map_frame_time = now;
    native_map_status->setVisible(false);
    native_map_view->ShowFrame(std::move(frame));
    if (first) {
        UpdateMapFrameState();
        UpdateMapHeader();
    }
}

void Companion::ClearBody() {
    while (QLayoutItem* item = body_layout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

void Companion::ShowPage(int index) {
    if (index != MAP_TAB) {
        objective_until = 0;
        SetNativeMapVisible(false);
    }
    if (index != CAMERA_TAB) camera_request = 0;
    tab = index;
    next_journal_sample = 0;
    SetMapRequested(tab == MAP_TAB);
    map_panel->setVisible(tab == MAP_TAB);
    scroll->setVisible(tab != MAP_TAB);
    scroll->verticalScrollBar()->setValue(0);
    ClearBody();
    live_journal = nullptr;
    journal_status = nullptr;
    camera_preview = nullptr;
    camera_preview_status = nullptr;
    camera_status = nullptr;
    camera_button = hide_button = roll_button = capture_button = nullptr;
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i) StyleTab(i, i == tab);
    if (tab == MISSIONS_TAB || tab == GEAR_TAB) {
        body_layout->addWidget(Heading(TAB_LABELS[tab], 31));
        Rule(body_layout);
        journal_status = Label("", 13, MUTED);
        body_layout->addWidget(journal_status);
        QVBoxLayout* journal_layout;
        auto* journal_widget = Column(&journal_layout);
        live_journal = journal_layout;
        body_layout->addWidget(journal_widget);
        RenderLiveJournal();
    } else if (tab == CAMERA_TAB) {
        RenderCamera();
    }
    if (!lost && game_state >= 0) LoadPageAssets(clock.elapsed() + 1);
    UpdateState();
}

void Companion::StyleTab(int index, bool selected) {
    const QString symbol = TAB_SYMBOLS[index];
    tab_labels[index]->setText(
        QString("<div align=center><span style=\"color:%1;font-size:%2px\">%3</span><br>"
                "<span style=\"color:%4\">%5</span></div>")
            .arg(Color(selected ? PINK : GOLD))
            .arg(Dp(13 * 1.45))
            .arg(symbol.toHtmlEscaped())
            .arg(Color(selected ? 0xffffd9eb : MUTED))
            .arg(QString(TAB_LABELS[index]).toHtmlEscaped()));
    tabs[index]->setStyleSheet(
        QString("QPushButton{background:%1;border:none;%2padding:%3px;}"
                "QPushButton:pressed{background:%4;}")
            .arg(Color(selected ? 0xff2e1a2c : BAR))
            .arg(selected ? QString("border-top:%1px solid %2;").arg(std::max(1, Dp(2))).arg(Color(PINK))
                          : QString())
            .arg(Dp(3))
            .arg(Color(SELECTED)));
}

void Companion::UpdateState() {
    UpdateMapFrameState();
    UpdateMapHeader();
    UpdateMapMission();
    UpdateCameraControls();
}

void Companion::UpdateMetrics(const std::optional<std::string>& payload) {
    if (metric_payload_set && payload == metric_payload) return;
    metric_payload_set = true;
    metric_payload = payload;
    Json values;
    if (payload) {
        const Json metrics = Json::parse(*payload, nullptr, false);
        if (metrics.is_object()) {
            const std::string name = OptString(metrics, "area");
            if (!name.empty() && name != area) {
                area = name;
                UpdateMapHeader();
            }
            values = OptArray(metrics, "values");
        }
    }
    auto metric = [&](size_t index) {
        return values.is_array() && index < values.size() ? OptDouble(values[index], -1) : -1.0;
    };
    health_gauge.Update(metric(0), metric(1), true);
    gravity_gauge.Update(metric(2), 100, false);
    special_gauge.Update(metric(3), metric(4), false);
    live_gems = values.is_array() ? OptIntAt(values, 5, -1) : -1;
    UpdateHeaderGems();
}

void Companion::UpdateHeaderGems() {
    const int amount = live_gems >= 0 ? live_gems : OptInt(journal, "gems", -1);
    const bool recorded = amount >= 0 && live_gems < 0 && !journal_live;
    SetText(gems_value, amount < 0 ? QString("—") : Q(Grouped(amount)));
    gems_value->setStyleSheet(
        QString("color:%1;background:transparent;padding:0;").arg(Color(recorded ? MUTED : GOLD)));
}

std::string Companion::AreaCode() const {
    const auto separator = area.find('_');
    return separator == std::string::npos ? area : area.substr(0, separator);
}

std::string Companion::AreaName() const {
    const std::string code = AreaCode();
    const std::string name = mission_text ? OptString(*mission_text, "area." + code) : "";
    if (!name.empty()) return name;
    if (code == "cc") return "Auldnoir";
    if (code == "ed") return "Pleajeune";
    if (code == "dt") return "Vendecentre";
    if (code == "id") return "Endestria";
    return "Map";
}

std::string Companion::RegionName() const {
    const std::string code = AreaCode();
    if (code == "cc" || code == "ed" || code == "dt" || code == "id") return "Hekseville";
    if (code == "go" || code == "up" || code == "po" || code == "lo") return "Jirga Para Lhao";
    return "";
}

std::string Companion::DistrictSubtitle(const std::string& region) const {
    return AreaCode() == "cc" ? "Old Town, " + region : region;
}

void Companion::UpdateJournal(const std::optional<std::string>& payload) {
    const bool live = payload && !payload->empty() && (*payload)[0] == '1';
    const std::string data = !payload || payload->size() < 2 ? "{}" : payload->substr(1);
    const bool freshness_changed = journal_live != live;
    journal_live = live;
    if (data == journal_payload) {
        if (freshness_changed) {
            UpdateJournalStatus();
            UpdateMapMission();
            UpdateHeaderGems();
        }
        return;
    }
    const Json previous = journal;
    Json parsed = Json::parse(data, nullptr, false);
    if (parsed.is_object()) {
        journal = std::move(parsed);
        journal_payload = data;
    } else {
        journal = Json::object();
        journal_payload = "{}";
    }
    tracked_mission = MissionGroup(OptString(journal, "selectedMission"));
    UpdateJournalStatus();
    UpdateMapMission();
    UpdateHeaderGems();
    if (tab == MISSIONS_TAB &&
        JournalChanged(previous, {"CurrentMissionName", "ReadyMissionName", "MissionReplay",
                                  "EventCheckPoint", "availableMissions", "selectedMission"})) {
        RenderLiveJournal();
    }
    if (tab == GEAR_TAB && JournalChanged(previous, {"Level", "upgrades", "equipped", "talismans"})) {
        RenderLiveJournal();
    }
}

bool Companion::JournalChanged(const Json& previous, std::initializer_list<const char*> keys) const {
    if (previous.empty() != journal.empty()) return true;
    for (const char* key : keys) {
        if (OptString(previous, key) != OptString(journal, key)) return true;
    }
    return false;
}

std::string Companion::MissionGroup(const std::string& code) {
    std::smatch match;
    return std::regex_match(code, match, MISSION_CODE) ? match[1].str() + match[2].str() : "";
}

std::vector<std::string> Companion::ReadyMissions() const {
    std::vector<std::string> ready;
    auto add = [&](const std::string& id) {
        if (std::find(ready.begin(), ready.end(), id) == ready.end()) ready.push_back(id);
    };
    add(MissionGroup(OptString(journal, "ReadyMissionName")));
    const Json& available = OptArray(journal, "availableMissions");
    for (size_t i = 0; i < available.size(); ++i) add(MissionGroup(OptString(available, i)));
    const std::string current = MissionGroup(OptString(journal, "CurrentMissionName"));
    std::erase_if(ready, [&](const std::string& id) { return id.empty() || id == current; });
    return ready;
}

std::string Companion::MissionKind(const std::string& code) const {
    std::smatch match;
    if (!std::regex_match(code, match, MISSION_CODE)) return "Mission";
    const std::string kind = match[1].str();
    if (kind == "sm") return "Side mission";
    if (kind == "cm") return "Challenge mission";
    if (kind == "ep" || kind == "eps") return "Episode " + match[2].str();
    return "Mission " + match[2].str();
}

std::string Companion::MissionLabel(const std::string& code) const {
    if (mission_text) {
        std::string title = OptString(*mission_text, code);
        if (title.empty() && code.rfind("eps", 0) == 0) title = OptString(*mission_text, "ep" + code.substr(3));
        if (!title.empty()) return title;
    }
    if (code.rfind("sm", 0) == 0 || code.rfind("cm", 0) == 0) return MissionKind(code) + " " + code.substr(2);
    return MissionKind(code);
}

void Companion::UpdateMapMission() {
    const std::string current = MissionGroup(OptString(journal, "CurrentMissionName"));
    std::string selected = tracked_mission.empty() ? current : tracked_mission;
    const bool reported = Has(journal, "CurrentMissionName") || Has(journal, "ReadyMissionName") ||
                          Has(journal, "availableMissions");
    std::string context;
    if (!selected.empty()) {
        context = !tracked_mission.empty() ? "Tracked mission" : "Mission in progress";
    } else {
        const auto ready = ReadyMissions();
        if (!ready.empty()) {
            selected = ready.front();
            context = "Ready to start";
        }
    }
    SetText(map_context, Q(!selected.empty() && !journal_live ? "Last recorded mission" : context));
    map_context->setVisible(!map_context->text().isEmpty());
    SetText(map_mission, Q(!selected.empty() ? MissionLabel(selected)
                           : reported      ? "No active mission"
                                           : "Waiting for mission data"));
    const std::string objective = journal_live && !current.empty() && current == selected
                                      ? Trim(OptString(journal, "missionObjective"))
                                      : "";
    SetText(map_objective, Q(objective));
    map_objective->setVisible(!objective.empty());
}

void Companion::UpdateJournalStatus() {
    if (!journal_status) return;
    const QString message = journal.empty() ? "Waiting for save data"
                            : journal_live  ? ""
                                            : "Showing last recorded progress";
    SetText(journal_status, message);
    journal_status->setVisible(!message.isEmpty());
}

void Companion::RenderLiveJournal() {
    if (!live_journal) return;
    while (QLayoutItem* item = live_journal->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    UpdateJournalStatus();
    if (journal.empty()) return;
    if (tab == MISSIONS_TAB) RenderMissions();
    if (tab == GEAR_TAB) RenderGear();
}

void Companion::RenderMissions() {
    const std::string current = MissionGroup(OptString(journal, "CurrentMissionName"));
    const auto ready = ReadyMissions();
    if (!mission_waypoint_message.empty()) {
        Append(live_journal, Label(Q(mission_waypoint_message), 14, GOLD), 6);
    }
    if (!current.empty()) {
        QVBoxLayout* card_layout;
        auto* card = Column(&card_layout);
        Paint(card, "card",
              QString("background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #342234,stop:1 #211b30);"
                      "border-left:%1px solid %2;")
                  .arg(std::max(1, Dp(3)))
                  .arg(Color(PINK)));
        card_layout->setContentsMargins(Dp(16), Dp(12), Dp(16), Dp(12));
        const std::string title = MissionLabel(current);
        const bool replay = !MissionGroup(OptString(journal, "MissionReplay")).empty();
        const std::string progress = replay ? "Replay in progress" : "In progress";
        card_layout->addWidget(Label(
            Q(title == MissionKind(current) ? progress : MissionKind(current) + " · " + progress), 13, GOLD));
        card_layout->addWidget(Heading(Q(title), 29));
        const std::string checkpoint = OptString(journal, "EventCheckPoint");
        if (!checkpoint.empty() && QString::fromStdString(checkpoint).compare("None", Qt::CaseInsensitive) != 0) {
            const std::string checkpoint_label = checkpoint.find(' ') != std::string::npos
                                                     ? "Checkpoint · " + checkpoint
                                                     : "Checkpoint recorded";
            card_layout->addWidget(Label(Q(checkpoint_label), 14, MUTED));
        }
        auto* objective = Button("Show objective on map", [this] { ShowObjective(); });
        StyleButton(objective, true);
        card_layout->addSpacing(Dp(5));
        card_layout->addWidget(objective, 0, Qt::AlignLeft);
        Append(live_journal, card, 14);
    }
    const bool selected_outside_list =
        !tracked_mission.empty() && tracked_mission != current &&
        std::find(ready.begin(), ready.end(), tracked_mission) == ready.end();
    if (selected_outside_list) {
        auto* title = Label("Tracked mission", 13, GOLD);
        title->setFont(Font(13, QFont::Medium));
        Append(live_journal, title, 14);
        Rule(live_journal);
        AppendReadyMission(tracked_mission);
    }
    if (ready.empty()) {
        if (current.empty() && !selected_outside_list) {
            const bool reported = Has(journal, "CurrentMissionName") || Has(journal, "ReadyMissionName") ||
                                  Has(journal, "availableMissions");
            Append(live_journal,
                   Label(reported ? "No missions in progress or ready to start" : "Waiting for mission data",
                         16, MUTED),
                   13);
        }
        return;
    }
    auto* title = Label("Ready to start", 13, GOLD);
    title->setFont(Font(13, QFont::Medium));
    Append(live_journal, title, 14);
    Rule(live_journal);
    for (const auto& id : ready) AppendReadyMission(id);
}

void Companion::AppendReadyMission(const std::string& id) {
    QHBoxLayout* row_layout;
    auto* row = Row(&row_layout);
    row_layout->setAlignment(Qt::AlignVCenter);
    QVBoxLayout* info_layout;
    auto* info = Column(&info_layout);
    const std::string name = MissionLabel(id);
    const std::string kind = MissionKind(id);
    info_layout->addWidget(Heading(Q(name), 18));
    if (name != kind) info_layout->addWidget(Label(Q(kind), 13, MUTED));
    row_layout->addWidget(info, 1);
    const bool tracked = id == tracked_mission;
    auto* track = Button(tracked ? "Clear waypoint" : "Set waypoint",
                         [this, id, tracked] { RequestMissionWaypoint(id, tracked); });
    track->setEnabled(mission_waypoint_request == 0);
    row_layout->addSpacing(Dp(5));
    row_layout->addWidget(track);
    Append(live_journal, row, 3);
    Rule(live_journal);
}

void Companion::RequestMissionWaypoint(const std::string& mission, bool clear) {
    if (mission_waypoint_request != 0) return;
    if (game_state < 0) {
        mission_waypoint_request = 0;
    } else {
        const auto request = CallValue<std::uint64_t>(
            Op::RequestMissionWaypoint, Writer{}.Put<std::uint8_t>(clear).PutBytes(mission));
        mission_waypoint_request = request ? static_cast<qint64>(*request) : 0;
    }
    if (mission_waypoint_request == 0) {
        mission_waypoint_message = "Waypoint unavailable";
    } else {
        clearing_mission_waypoint = clear;
        mission_waypoint_until = clock.elapsed() + 1 + MAP_TIMEOUT_MS;
        mission_waypoint_message = clear ? "Clearing waypoint…" : "Setting waypoint…";
    }
    if (tab == MISSIONS_TAB) RenderLiveJournal();
}

void Companion::PollMissionWaypoint(qint64 now) {
    if (mission_waypoint_request == 0) return;
    const auto result = CallValue<std::int32_t>(
        Op::MissionWaypointResult, Writer{}.Put<std::uint64_t>(static_cast<std::uint64_t>(mission_waypoint_request)));
    if (!result) return;
    if (*result == 0 && now < mission_waypoint_until) return;
    mission_waypoint_request = 0;
    if (*result > 0) {
        mission_waypoint_message = clearing_mission_waypoint ? "Waypoint cleared" : "Waypoint set";
    } else {
        mission_waypoint_message = clearing_mission_waypoint ? "Could not clear the waypoint"
                                                             : "Mission waypoint unavailable here";
    }
    if (tab == MISSIONS_TAB) RenderLiveJournal();
}

void Companion::RenderGear() {
    QHBoxLayout* filters_layout;
    auto* filters = Row(&filters_layout);
    auto* talismans = Button("Talismans", [this] { SelectGear(false); });
    auto* upgrades = Button("Power Up", [this] { SelectGear(true); });
    StyleButton(talismans, !power_up);
    StyleButton(upgrades, power_up);
    filters_layout->addWidget(talismans);
    filters_layout->addSpacing(Dp(5));
    filters_layout->addWidget(upgrades);
    filters_layout->addStretch(1);
    Append(live_journal, filters, 12);
    if (power_up) {
        RenderUpgrades();
    } else {
        RenderTalismans();
    }
}

void Companion::SelectGear(bool upgrades) {
    power_up = upgrades;
    RenderLiveJournal();
    scroll->verticalScrollBar()->setValue(0);
}

std::string TalismanNumber(int slot) {
    char text[32];
    std::snprintf(text, sizeof(text), "Talisman %03d", slot);
    return text;
}

const Json* InventoryItem(const Json& inventory, int slot) {
    if (!inventory.is_array() || slot <= 0) return nullptr;
    for (const auto& item : inventory) {
        if (item.is_object() && OptInt(item, "slot") == slot) return &item;
    }
    return nullptr;
}

std::string Companion::TalismanName(const Json& item) const {
    const std::string fallback = TalismanNumber(OptInt(item, "slot"));
    if (!skill_text) return fallback;
    const Json& names = OptObject(*skill_text, "names");
    if (!names.is_object()) return fallback;
    return OptString(names, std::to_string(OptInt(item, "nameId")), fallback);
}

void Companion::RenderTalismans() {
    const Json& inventory = OptArray(journal, "talismans");
    const Json& equipped = OptArray(journal, "equipped");
    if (!equipped.is_array()) {
        Append(live_journal, Label("Waiting for talisman data", 15, MUTED), 10);
        return;
    }
    QVBoxLayout* list_layout;
    auto* list = Column(&list_layout);
    list_layout->addWidget(Heading("Equipped", 19));
    const Json* current = nullptr;
    const int current_slot = OptIntAt(equipped, static_cast<size_t>(selected_talisman), -1);
    for (int i = 0; i < static_cast<int>(SHAPES.size()); ++i) {
        const int slot = OptIntAt(equipped, static_cast<size_t>(i), -1);
        const Json* item = InventoryItem(inventory, slot);
        const std::string name = item ? TalismanName(*item)
                                 : slot == 0 ? "Empty"
                                 : slot < 0  ? "Unavailable"
                                             : TalismanNumber(slot);
        if (i == selected_talisman) current = item;
        const QPixmap* icon =
            item ? Art(STONE_ART + i * ART_COLORS + std::clamp(OptInt(*item, "color"), 0, ART_COLORS - 1))
                 : nullptr;
        list_layout->addWidget(GearRow(Q(name), SHAPES[i], icon, SHAPE_SYMBOLS[i], i == selected_talisman,
                                       [this, i] {
                                           selected_talisman = i;
                                           RenderLiveJournal();
                                       }));
        Rule(list_layout);
    }
    QVBoxLayout* detail_layout;
    auto* detail = DetailPanel(&detail_layout);
    detail_layout->addWidget(Heading(
        Q(current ? TalismanName(*current) : std::string(SHAPES[selected_talisman]) + " slot"), 18));
    if (current) {
        detail_layout->addWidget(
            Label(OptBool(*current, "protected") ? "Equipped · Protected" : "Equipped", 13, GOLD));
        RenderTalismanSkills(detail_layout, OptArray(*current, "skills"));
    } else {
        detail_layout->addWidget(Label(Q(current_slot == 0 ? "Empty"
                                         : current_slot < 0 ? "Unavailable"
                                                            : TalismanNumber(current_slot)),
                                       14, MUTED));
    }
    Append(live_journal, DetailLayout(list, detail), 12);
}

void Companion::RenderTalismanSkills(QVBoxLayout* detail, const Json& skills) {
    const Json* texts = skill_text ? &OptObject(*skill_text, "skills") : nullptr;
    bool has_skill = false;
    if (skills.is_array()) {
        for (size_t i = 0; i < skills.size(); ++i) {
            const int skill = OptIntAt(skills, i, 0);
            if (skill == 0) continue;
            has_skill = true;
            const std::string fallback = "Skill " + std::to_string(skill);
            const Json* text = nullptr;
            if (texts && texts->is_object()) {
                const Json& found = OptObject(*texts, std::to_string(skill));
                if (found.is_object()) text = &found;
            }
            detail->addWidget(Label(Q(text ? OptString(*text, "name", fallback) : fallback), 14, PAPER));
            if (text && !OptString(*text, "detail").empty()) {
                std::string description = OptString(*text, "detail");
                std::replace(description.begin(), description.end(), '\n', ' ');
                detail->addWidget(Label(Q(description), 13, MUTED));
            }
        }
    }
    if (!has_skill) detail->addWidget(Label("No skill recorded", 14, MUTED));
}

void Companion::RenderUpgrades() {
    const Json& upgrades = OptObject(journal, "upgrades");
    if (!upgrades.is_object()) {
        Append(live_journal, Label("Waiting for upgrade data", 15, MUTED), 10);
        return;
    }
    QVBoxLayout* list_layout;
    auto* list = Column(&list_layout);
    list_layout->addWidget(
        Heading(Q(Has(journal, "Level") ? "Base level " + Number(journal, "Level") : "Upgrades"), 19));
    for (int i = 0; i < static_cast<int>(UPGRADE_KEYS.size()); ++i) {
        const Json& upgrade = OptObject(upgrades, UPGRADE_KEYS[i]);
        const std::string level = upgrade.is_object() && Has(upgrade, "level")
                                      ? "Lv. " + Number(upgrade, "level")
                                      : "Unavailable";
        list_layout->addWidget(GearRow(UPGRADE_NAMES[i], Q(level), Art(UPGRADE_ART + i), "",
                                       i == selected_upgrade, [this, i] {
                                           selected_upgrade = i;
                                           RenderLiveJournal();
                                       }));
        Rule(list_layout);
    }
    QVBoxLayout* detail_layout;
    auto* detail = DetailPanel(&detail_layout);
    detail_layout->addWidget(Heading(UPGRADE_NAMES[selected_upgrade], 18));
    const Json& selected = OptObject(upgrades, UPGRADE_KEYS[selected_upgrade]);
    if (selected.is_object() && Has(selected, "level")) {
        std::string level = "Level " + Number(selected, "level");
        if (Has(selected, "cap")) level += " / " + Number(selected, "cap");
        detail_layout->addWidget(Label(Q(level), 14, GOLD));
    }
    detail_layout->addWidget(Label(UPGRADE_DETAILS[selected_upgrade], 14, MUTED));
    Append(live_journal, DetailLayout(list, detail), 12);
}

QWidget* Companion::DetailLayout(QWidget* list, QWidget* detail) {
    if (Compact()) {
        QVBoxLayout* layout;
        auto* widget = Column(&layout);
        layout->addWidget(list);
        layout->addSpacing(Dp(11));
        layout->addWidget(detail);
        return widget;
    }
    QHBoxLayout* layout;
    auto* widget = Row(&layout);
    layout->setAlignment(Qt::AlignTop);
    layout->addWidget(list, 100, Qt::AlignTop);
    layout->addSpacing(Dp(14));
    layout->addWidget(detail, 72, Qt::AlignTop);
    return widget;
}

QWidget* Companion::DetailPanel(QVBoxLayout** layout) {
    auto* detail = Column(layout);
    Paint(detail, "detail",
          QString("background:%1;border-top:%2px solid %3;")
              .arg(Color(PANEL))
              .arg(std::max(1, Dp(1)))
              .arg(Color(GOLD)));
    (*layout)->setContentsMargins(Dp(12), Dp(10), Dp(12), Dp(10));
    return detail;
}

QPushButton* Companion::GearRow(const QString& name, const QString& meta, const QPixmap* art,
                                const QString& symbol, bool selected, std::function<void()> action) {
    QLabel* text;
    QLabel* icon;
    auto* row = RichButton(&text, &icon, std::move(action));
    const QString prefix = !art && !symbol.isEmpty() ? symbol + "  " : QString();
    text->setFont(Font(14, QFont::Medium));
    text->setText(QString("<span style=\"color:%1\">%2</span><br>"
                          "<span style=\"color:%3;font-size:%4px\">%5</span>")
                      .arg(Color(PAPER), Escape(prefix + name), Color(MUTED))
                      .arg(Dp(14 * .8))
                      .arg(Escape(meta)));
    if (art) {
        icon->setPixmap(art->scaled(Dp(24), Dp(24), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        icon->show();
    }
    row->layout()->setContentsMargins(Dp(9), Dp(5), Dp(9), Dp(5));
    row->setMinimumHeight(Dp(48));
    const QRgb color = selected ? SELECTED : INK;
    row->setStyleSheet(
        QString("QPushButton{background:%1;border:none;%2text-align:left;}"
                "QPushButton:pressed{background:%3;border:%4px solid %5;}")
            .arg(Color(color))
            .arg(selected ? QString("border-left:%1px solid %2;").arg(std::max(1, Dp(2))).arg(Color(PINK))
                          : QString())
            .arg(Color(SELECTED))
            .arg(std::max(1, Dp(1)))
            .arg(Color(PINK)));
    return row;
}

void Companion::RenderCamera() {
    body_layout->addWidget(Heading("Camera", 31));
    Rule(body_layout);
    auto* image = new Overlay;
    Paint(image, "camera", "background:#09090f;");
    camera_preview = new QLabel(image);
    camera_preview->setAlignment(Qt::AlignCenter);
    camera_preview->setStyleSheet("background:transparent;");
    camera_preview_status = Label("Waiting for game view", 14, MUTED);
    camera_preview_status->setParent(image);
    camera_preview_status->setAlignment(Qt::AlignCenter);
    auto* caption = OverlayLabel("Game view", 12, PAPER);
    caption->setParent(image);
    QPointer<QLabel> preview = camera_preview;
    QPointer<QLabel> status = camera_preview_status;
    image->place = [this, image, preview, status, caption] {
        const QRect area = image->rect();
        if (preview) {
            preview->setGeometry(area);
            if (!camera_image.isNull()) {
                preview->setPixmap(QPixmap::fromImage(camera_image.scaled(
                    area.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            }
        }
        if (status) status->setGeometry(area);
        caption->adjustSize();
        caption->move(Dp(6), area.height() - caption->height() - Dp(6));
        caption->raise();
    };
    QVBoxLayout* actions_layout;
    auto* actions = Column(&actions_layout);
    camera_button = Button("Open camera", [this] { Send(CAMERA, ""); });
    StyleButton(camera_button, true);
    actions_layout->addWidget(camera_button);
    hide_button = Button("Hide viewfinder", [this] { Send(HIDE, ""); });
    capture_button = Button("Save screenshot", [this] { Send(CAPTURE, "Screenshot requested"); });
    roll_button = Button("Picture roll", [this] { Send(ROLL, "Opens on the main screen"); });
    Append(actions_layout, hide_button, 5);
    Append(actions_layout, capture_button, 5);
    Append(actions_layout, roll_button, 5);
    camera_status = Label("", 13, GOLD);
    Append(actions_layout, camera_status, 5);
    actions_layout->addStretch(1);
    QWidget* content;
    if (Compact()) {
        QVBoxLayout* layout;
        content = Column(&layout);
        image->setFixedHeight(Dp(170));
        layout->addWidget(image);
        layout->addSpacing(Dp(9));
        layout->addWidget(actions);
    } else {
        QHBoxLayout* layout;
        content = Row(&layout);
        image->setFixedHeight(Dp(198));
        layout->addWidget(image, 140);
        layout->addSpacing(Dp(12));
        layout->addWidget(actions, 100);
    }
    body_layout->addSpacing(Dp(14));
    body_layout->addWidget(content);
    camera_image = QImage{};
    next_camera_frame = 0;
}

void Companion::UpdateCameraControls() {
    if (tab != CAMERA_TAB || !camera_status) return;
    const bool camera = HasState(STATE_CAMERA);
    const bool ready = game_state >= 0 && !HasState(STATE_BUSY);
    SetText(camera_button, camera ? "Put away camera" : "Open camera");
    camera_button->setEnabled(ready);
    hide_button->setVisible(camera);
    SetText(hide_button, HasState(STATE_VIEWFINDER_HIDDEN) ? "Show viewfinder" : "Hide viewfinder");
    hide_button->setEnabled(ready && camera);
    capture_button->setEnabled(ready);
    roll_button->setEnabled(ready && camera);
}

void Companion::Send(int action, const QString& message) {
    if (game_state < 0) return;
    if (!Action(action)) {
        if (camera_status) SetText(camera_status, "Input unavailable. Try again");
        return;
    }
    game_state |= STATE_BUSY;
    if (camera_status) SetText(camera_status, message);
    next_camera_frame = 0;
    UpdateCameraControls();
}

void Companion::PollCamera(qint64 now) {
    if (!camera_preview) return;
    if (camera_request != 0 && now - camera_request_time >= MAP_TIMEOUT_MS) {
        camera_request = 0;
        next_camera_frame = now + CAMERA_INTERVAL_MS;
    }
    if (camera_request == 0) {
        if (now < next_camera_frame) return;
        const auto request = CallValue<std::uint64_t>(Op::RequestPreview);
        camera_request = request ? static_cast<qint64>(*request) : 0;
        camera_request_time = now;
        if (camera_request == 0) {
            next_camera_frame = now + CAMERA_INTERVAL_MS;
            return;
        }
    }
    const auto png = CallBytes(Op::Preview, Writer{}.Put<std::uint64_t>(static_cast<std::uint64_t>(camera_request)));
    if (!png || png->empty()) return;
    QImage frame = QImage::fromData(png->data(), static_cast<int>(png->size()), "PNG");
    if (frame.isNull() || !camera_preview) return;
    camera_request = 0;
    next_camera_frame = clock.elapsed() + 1 + CAMERA_INTERVAL_MS;
    camera_image = std::move(frame);
    if (camera_preview_status) camera_preview_status->setVisible(false);
    if (auto* image = static_cast<Overlay*>(camera_preview->parentWidget()); image && image->place) {
        image->place();
    }
}

template <typename Result>
void Companion::InBackground(std::function<Result(Link&)> work, std::function<void(Result)> done) {
    QPointer<Companion> self(this);
    const std::string path = socket_path;
    QThreadPool::globalInstance()->start([self, path, work, done] {
        Link worker{path};
        auto result = std::make_shared<Result>(work(worker));
        QMetaObject::invokeMethod(
            qApp,
            [self, done, result] {
                if (self) done(std::move(*result));
            },
            Qt::QueuedConnection);
    });
}

std::optional<Json> ReadText(Link& worker, Op op) {
    const auto answer = worker.Call(op);
    if (!answer) return std::nullopt;
    Reader in{*answer};
    const auto bytes = in.GetBytes();
    if (in.Failed() || bytes.empty()) return std::nullopt;
    Json parsed = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    return parsed.is_object() ? std::optional<Json>{std::move(parsed)} : std::nullopt;
}

std::vector<QImage> ReadGearArt(Link& worker) {
    const auto answer = worker.Call(Op::MenuArt);
    if (!answer) return {};
    Reader in{*answer};
    const bool present = in.Get<std::uint8_t>() != 0;
    const auto count = in.Get<std::uint32_t>();
    const int end = UPGRADE_ART + static_cast<int>(UPGRADE_KEYS.size());
    if (in.Failed() || !present || count < static_cast<std::uint32_t>(end)) return {};
    std::vector<QImage> art(end);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto png = in.GetBytes();
        if (in.Failed()) return {};
        if (static_cast<int>(i) >= STONE_ART && static_cast<int>(i) < end && !png.empty()) {
            art[i] = QImage::fromData(png.data(), static_cast<int>(png.size()), "PNG");
        }
    }
    return art;
}

void Companion::LoadPageAssets(qint64 now) {
    if ((tab == MAP_TAB || tab == MISSIONS_TAB) && !mission_text && !mission_loading && now >= mission_retry) {
        mission_loading = true;
        InBackground<std::optional<Json>>(
            [](Link& worker) { return ReadText(worker, Op::MissionText); },
            [this](std::optional<Json> result) {
                mission_loading = false;
                mission_text = std::move(result);
                mission_retry = clock.elapsed() + 1 + 30000;
                UpdateMapHeader();
                UpdateMapMission();
                if (tab == MISSIONS_TAB) RenderLiveJournal();
            });
    }
    if (tab != GEAR_TAB) return;
    if (!skill_text && !skill_loading && now >= skill_retry) {
        skill_loading = true;
        InBackground<std::optional<Json>>(
            [](Link& worker) { return ReadText(worker, Op::TalismanText); },
            [this](std::optional<Json> result) {
                skill_loading = false;
                skill_text = std::move(result);
                skill_retry = clock.elapsed() + 1 + 30000;
                if (tab == GEAR_TAB) RenderLiveJournal();
            });
    }
    if (!gear_art_loaded && !art_loading && now >= art_retry) {
        art_loading = true;
        InBackground<std::vector<QImage>>(
            [](Link& worker) { return ReadGearArt(worker); },
            [this](std::vector<QImage> result) {
                art_loading = false;
                art_retry = clock.elapsed() + 1 + 30000;
                if (!result.empty()) {
                    gear_art.clear();
                    for (const auto& picture : result) gear_art.push_back(QPixmap::fromImage(picture));
                    gear_art_loaded = true;
                }
                if (tab == GEAR_TAB) RenderLiveJournal();
            });
    }
}

// ---- Start -------------------------------------------------------------------------------------

void LoadFonts() {
    // The AppImage carries DejaVu Sans, which has the symbols the tabs and rows use.
    const QDir fonts(QCoreApplication::applicationDirPath() + "/../share/gr2port/fonts");
    QString family;
    for (const auto& file : fonts.entryList({"*.ttf", "*.otf"}, QDir::Files, QDir::Name)) {
        const int id = QFontDatabase::addApplicationFont(fonts.filePath(file));
        const auto families = QFontDatabase::applicationFontFamilies(id);
        if (family.isEmpty() && !families.isEmpty()) family = families.front();
    }
    if (!family.isEmpty()) {
        QFont font(family);
        font.setStyleStrategy(QFont::PreferAntialias);
        QApplication::setFont(font);
    }
}

QScreen* LowerScreen(bool armada) {
    const auto screens = QGuiApplication::screens();
    if (armada) return QGuiApplication::primaryScreen();
    // Without ArmadaOS and with one screen, the only screen is the game's.
    if (screens.size() <= 1) return nullptr;
    // Desktop Mode: the screen that isn't the main one, the smaller if there are several.
    QScreen* best = nullptr;
    for (QScreen* screen : screens) {
        if (screen == QGuiApplication::primaryScreen()) continue;
        const auto area = screen->geometry().width() * screen->geometry().height();
        if (!best || area < best->geometry().width() * best->geometry().height()) best = screen;
    }
    return best;
}

double DensityFor(QSize size) {
    // The Thor's lower screen (1240x1080) comes out near Android's 472x411 dp there.
    const double long_side = std::max(size.width(), size.height());
    const double short_side = std::min(size.width(), size.height());
    if (long_side <= 0 || short_side <= 0) return 1.0;
    return std::clamp(std::min(long_side / 472.0, short_side / 411.0), 1.0, 4.0);
}

// Holds the companion and builds it again for the window's real size, so it always fills the
// lower screen, whatever size the compositor gives it.
class Host : public QWidget {
public:
    Host(std::string socket_path_, std::optional<double> fixed_density_)
        : socket_path{std::move(socket_path_)}, fixed_density{fixed_density_} {
        setWindowTitle("Gravity Rush 2 Companion");
        Paint(this, "host", QString("background:%1;").arg(Color(INK)));
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        rebuild.setSingleShot(true);
        QObject::connect(&rebuild, &QTimer::timeout, this, [this] { Build(); });
    }

    void Build() {
        const QSize area = size();
        if (area.width() < 64 || area.height() < 64) return;
        const double density = fixed_density.value_or(DensityFor(area));
        if (child && built_size == area) return;
        if (child && std::abs(density - built_density) < 0.01 &&
            std::abs(area.width() / density - built_width_dp) < 1) {
            built_size = area;
            return;
        }
        std::fprintf(stderr, "companion: layout for %dx%d, scale %.2f\n", area.width(), area.height(),
                     density);
        if (child) {
            layout()->removeWidget(child);
            delete child;
            child = nullptr;
        }
        built_size = area;
        built_density = density;
        built_width_dp = area.width() / density;
        child = new Companion(socket_path, density, built_width_dp);
        layout()->addWidget(child);
        child->show();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        // Build once the size settles, not for every step of a resize.
        rebuild.start(child ? 250 : 0);
    }

private:
    std::string socket_path;
    std::optional<double> fixed_density;
    QTimer rebuild;
    Companion* child = nullptr;
    QSize built_size;
    double built_density = 0, built_width_dp = 0;
};

// Only one companion at a time: a second one would fight the first for the lower screen.
bool TakeInstanceLock(const std::string& socket_path) {
    const std::string path = socket_path + ".lock";
    const int fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return true;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    return true; // Held until the process ends.
}

std::optional<QSize> SizeOverride() {
    const char* value = std::getenv("GR2PORT_COMPANION_SIZE");
    int width = 0, height = 0;
    if (value && std::sscanf(value, "%dx%d", &width, &height) == 2 && width >= 200 && height >= 200) {
        return QSize(width, height);
    }
    return std::nullopt;
}

} // namespace

int Run(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s %s SOCKET\n", argv[0], CompanionOption);
        return 2;
    }
    const std::string socket_path = argv[2];
    if (!TakeInstanceLock(socket_path)) {
        std::fprintf(stderr, "companion: already running; this copy closes\n");
        return 0;
    }
    const bool armada = ::access("/usr/bin/armada-run-bottom", X_OK) == 0 &&
                        !std::getenv("GR2PORT_COMPANION_DESKTOP");
    if (armada) {
        // armada-run-bottom may write the lower screen's settings just as we start.
        bool loaded = false;
        for (int i = 0; i < 50 && !(loaded = LoadArmadaBottomEnv()); ++i) ::usleep(100000);
        std::fprintf(stderr, "companion: lower screen %s, DISPLAY=%s\n",
                     loaded ? "settings loaded" : "settings not found",
                     std::getenv("DISPLAY") ? std::getenv("DISPLAY") : "(none)");
        ::setenv("QT_QPA_PLATFORM", "xcb", 1);
    }
    // The companion does its own scaling for the lower screen. Scale settings meant for the main
    // screen or the desktop would make it too big or too small there.
    for (const char* name : {"QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_AUTO_SCREEN_SCALE_FACTOR",
                             "QT_FONT_DPI", "QT_SCALE_FACTOR_ROUNDING_POLICY", "QT_DEVICE_PIXEL_RATIO"}) {
        ::unsetenv(name);
    }
    ::setenv("QT_ENABLE_HIGHDPI_SCALING", "0", 1);
    QApplication app(argc, argv);
    QApplication::setApplicationName("GR2port Companion");
    LoadFonts();

    QScreen* screen = LowerScreen(armada);
    const bool windowed = std::getenv("GR2PORT_COMPANION_WINDOW") != nullptr;
    if (!screen && !windowed) {
        std::fprintf(stderr, "companion: no second screen found\n");
        return 3;
    }
    if (!screen) screen = QGuiApplication::primaryScreen();
    for (QScreen* each : QGuiApplication::screens()) {
        std::fprintf(stderr, "companion: screen %s %dx%d at %d,%d, pixel ratio %.2f\n",
                     qPrintable(each->name()), each->geometry().width(), each->geometry().height(),
                     each->geometry().x(), each->geometry().y(), each->devicePixelRatio());
    }

    const auto size_override = SizeOverride();
    Host window(socket_path, windowed ? std::optional<double>{1.0} : std::nullopt);
    window.setWindowFlag(Qt::FramelessWindowHint, !windowed);
    window.winId();
    if (window.windowHandle()) window.windowHandle()->setScreen(screen);
    if (windowed) {
        window.resize(size_override.value_or(QSize(620, 540)));
        window.show();
    } else if (size_override) {
        window.setGeometry(QRect(screen->geometry().topLeft(), *size_override));
        window.show();
    } else {
        window.setGeometry(screen->geometry());
        window.showFullScreen();
    }
    window.Build();

    BottomClaim claim;
    QTimer reclaim;
    if (armada && claim.Load()) {
        claim.Claim(static_cast<unsigned long>(window.winId()));
        // Steam or ArmadaLive can take the lower screen back; keep claiming it, as the Thor's
        // other companions do.
        QObject::connect(&reclaim, &QTimer::timeout, &window,
                         [&] { claim.Claim(static_cast<unsigned long>(window.winId())); });
        reclaim.start(2000);
    }
    return app.exec();
}

} // namespace Gr2Port::CompanionUi
