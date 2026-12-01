// 默认离线；SSH 的 --local-transfer 额外验证本机测试服务器，不读取用户连接配置。
#include <fstream>
#include <iterator>
#ifdef AINO_PROBE_SSH
#define WinMain aino_ssh_entry
#include "../../examples/ssh_client.cpp"
#undef WinMain
#elif defined(AINO_PROBE_POMODORO)
#define main aino_pomodoro_entry
#include "../../examples/pomodoro.cpp"
#undef main
#else
#define main aino_function_entry
#include "../../examples/function_viewer.cpp"
#undef main
#endif

namespace {
#ifdef AINO_PROBE_SSH
std::string read_text_file(const std::string& path) {
    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
#endif
int passed = 0, failed = 0;
void expect(bool ok, const char* name) {
    if (ok) ++passed;
    else { ++failed; std::printf("FAIL: %s\n", name); }
}

struct ExampleFrame {
    aino::Ui ui;
    aino::detail::GdiTextRenderer text;
    aino::detail::Canvas canvas;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr, previous = nullptr;
    ExampleFrame() {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 960;
        info.bmiHeader.biHeight = -640;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        dc = CreateCompatibleDC(nullptr);
        previous = HBITMAP(SelectObject(dc, bitmap));
        canvas.px = static_cast<uint8_t*>(pixels);
        canvas.w = 960; canvas.h = 640; canvas.stride = 960 * 4;
        canvas.platform_dc = dc;
        text.init(1, {}, {});
        ui.impl->canvas = &canvas;
        ui.impl->text = &text;
    }
    ~ExampleFrame() {
        text.release();
        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    template<class Draw> void frame(Draw draw, aino::Input in = {}) {
        ui.impl->input = in;
        ui.begin_frame(960, 640, 1.f / 60, 1);
        ui.clear(ui.theme().window_bg);
        draw();
        ui.end_frame();
    }
    template<class Draw> void click(Draw draw, float x, float y) {
        aino::Input in;
        in.mouse = {x, y};
        in.down[0] = in.pressed[0] = true;
        frame(draw, in);
        in.down[0] = in.pressed[0] = false;
        in.released[0] = true;
        frame(draw, in);
    }
    template<class Draw> void key(Draw draw, int code, bool ctrl = false) {
        aino::Input in;
        in.key_pressed[code] = true;
        in.key_ctrl[code] = ctrl;
        in.key_down[aino::KEY_CTRL] = ctrl;
        frame(draw, in);
    }
};
}

#ifdef AINO_PROBE_SSH
static void await_profiles(App& app) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (app.profiles_busy() && !app.profile_done.load()) {
        if (std::chrono::steady_clock::now() >= deadline) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    app.collect_profiles();
    expect(!app.profiles_busy(), "profile worker completes within deadline");
}
static bool commit_profile(App& app, const Profile& p, int index) {
    if (!save_profile(app, p, index)) return false;
    await_profiles(app);
    return app.profile_ok;
}
#endif

int main(int argc, char** argv) {
#ifdef AINO_PROBE_SSH
    // 所有持久化回归都重定向到专用目录；写入前先验证每条路径，失败即退出。
    struct TemporaryHome {
        std::filesystem::path root;
        std::string old;
        bool had_old = false;
        TemporaryHome() {
            if (const char* value = std::getenv("AINO_SSH_HOME")) { old = value; had_old = true; }
            root = std::filesystem::temp_directory_path() / ("aino-profile-" +
                std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
            std::filesystem::create_directories(root);
            _putenv_s("AINO_SSH_HOME", root.u8string().c_str());
        }
        ~TemporaryHome() {
            _putenv_s("AINO_SSH_HOME", had_old ? old.c_str() : "");
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    } temporary_home;
    auto isolated = [&](const std::string& path) {
        const auto relative = std::filesystem::u8path(path).lexically_relative(temporary_home.root);
        return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
    };
    if (!isolated(cfg_file()) || !isolated(download_file()) ||
        !isolated(ssh_config_path()) || !isolated(sshc::KnownHosts{}.path)) {
        std::puts("FAIL: refusing persistence tests outside the dedicated test home");
        return 1;
    }
#endif
    ExampleFrame f;
#ifdef AINO_PROBE_SSH
    {
        ProfileStore store;
        std::string decoded;
        {
            const std::string valid = "\"\\uD83D\\uDE00\"", invalid = "\"\\uZZZZ\"";
            JsonScan unicode(valid), broken(invalid);
            expect(unicode.str(&decoded) && decoded == "\xF0\x9F\x98\x80" && !broken.str(&decoded),
                   "profile migration decodes surrogate pairs and rejects invalid Unicode escapes");
        }
        const std::string damaged = "[{\"name\":\"damaged\",\"host\":\"example\",\"pass\":\"x:0z\",\"remember\":1}]";
        std::string error;
        expect(sshc::atomic_write_file(cfg_file(), damaged, &error), "prepare damaged legacy secret");
        auto loaded = store.load();
        expect(loaded.size() == 1 && loaded[0].secret_unavailable && loaded[0].stored_pass == "x:0z"
            && read_text_file(cfg_file()) == damaged, "loading damaged legacy secret preserves its original record");
        expect(store.save(loaded, &error) && store.load()[0].stored_pass == "x:0z",
               "saving unrelated profile fields preserves an unavailable legacy secret");
        const std::string truncated = "[{\"host\":\"example\",\"pass\":\"legacy\",\"remember\":1}";
        expect(sshc::atomic_write_file(cfg_file(), truncated, &error), "prepare truncated profile array");
        (void)store.load();
        expect(read_text_file(cfg_file()) == truncated && !store.warning.empty(),
               "automatic migration never overwrites an incomplete profile document");
        expect(!store.save(loaded, &error) && read_text_file(cfg_file()) == truncated,
               "ordinary save cannot overwrite an incomplete profile document");
        const std::string unknown = R"([{"host":"example","future":{"text":"}]\\\"[","array":[{},[1,-2.5e2,true,null]]}}])";
        expect(sshc::atomic_write_file(cfg_file(), unknown, &error), "prepare unknown nested fields");
        const auto parsed = store.load();
        expect(parsed.size() == 1 && !store.writable && !store.save(loaded, &error)
            && read_text_file(cfg_file()) == unknown, "nested strings and unknown fields survive a refused save");
        const std::string trailing = R"([{"host":"example"},])";
        expect(sshc::atomic_write_file(cfg_file(), trailing, &error), "prepare invalid trailing comma");
        expect(store.load().empty() && !store.save(loaded, &error), "invalid JSON is read-only");
        expect(sshc::atomic_write_file(cfg_file(), "[]", &error), "reset dedicated profile fixture");
    }
    expect(std::string(explain_fail(FailStage::KeyExchange).title) == "SSH 密钥交换失败",
           "key exchange failure has its own accurate title");
    expect(std::string(explain_fail(FailStage::KeyExchange).advice).find("WinCNG") != std::string::npos,
           "key exchange advice identifies the client crypto dependency");
    expect(std::string(explain_fail(FailStage::Handshake).title).find("不是 SSH") == std::string::npos &&
           std::string(explain_fail(FailStage::Handshake).advice).find("不是 SSH") == std::string::npos,
           "an incomplete handshake does not label the peer as a non SSH service");
    expect(std::string(explain_fail(FailStage::Auth).title).find("账号认证失败") != std::string::npos,
           "authentication rejection does not claim the password is wrong");
    expect(std::string(explain_fail(FailStage::Input).advice).find("尚未") != std::string::npos,
           "invalid local identity is distinct from server authentication failure");
    {
        App app;
        ProfileStore store;
        Profile dirty;
        dirty.host = " \t host.example \r\n";
        dirty.user = " aino\t\t\t\t";
        dirty.remember = true;
        dirty.pass = " \t sample pass \t ";
        expect(commit_profile(app, dirty, -1), "profile normalizes identity boundary whitespace");
        const auto saved = store.load();
        expect(saved.size() == 1 && saved[0].host == "host.example" && saved[0].user == "aino",
               "normalized host and username persist without invisible suffixes");
        expect(saved.size() == 1 && saved[0].pass == dirty.pass,
               "identity normalization preserves password bytes including whitespace");
        const auto original_secret = app.profiles[0].stored_pass;
        auto renamed = app.profiles[0];
        renamed.name = "renamed";
        expect(commit_profile(app, renamed, 0) && app.profiles[0].stored_pass == original_secret,
               "unchanged password reuses the protected value across metadata edits");
        const std::string before = read_text_file(cfg_file());
        dirty.user = "ai\tno";
        expect(!commit_profile(app, dirty, 0) && app.status.find("用户名") != std::string::npos &&
               read_text_file(cfg_file()) == before && app.profiles[0].user == "aino",
               "embedded username control rejects save without changing disk or model");
        dirty.user = "aino";
        dirty.host = "host\n.example";
        expect(!commit_profile(app, dirty, 0) && read_text_file(cfg_file()) == before,
               "embedded host control rejects save");
        Engine engine;
        std::string error;
        expect(!engine.connect("no-network.invalid", 22, "ai\tno", "unused", "", &error) &&
               engine.fail_stage() == FailStage::Input && error.find("用户名") != std::string::npos,
               "engine rejects malformed username before DNS or authentication");
        expect(!engine.connect("no-network.invalid", 0, "aino", "unused", "", &error) &&
               engine.fail_stage() == FailStage::Input,
               "engine rejects invalid port before network access");
        expect(!engine.connect("no-network.invalid", 22, "\t ", "unused", "", &error) &&
               engine.fail_stage() == FailStage::Input && error.find("用户名不能为空") != std::string::npos,
               "engine rejects empty normalized username before network access");
        engine.request_stop(); engine.request_stop();
        expect(!engine.connect("no-network.invalid", 22, "aino", "unused", "", &error)
            && error.find("取消") != std::string::npos,
            "permanent stop rejects a subsequent connection before DNS and is idempotent");
    }
    {
        App app;
        ProfileStore store;
        Profile profile;
        profile.name = "saved";
        profile.host = "original.example";
        expect(commit_profile(app, profile, -1), "save profile persists before publishing model");
        expect(store.load().size() == 1, "saved profile reloads");
        app.draft = profile;
        app.draft.host = "edited.example";
        app.editing = 0;
        app.editor_open = true;
        const HANDLE held = CreateFileW(std::filesystem::path(cfg_file()).c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        expect(held != INVALID_HANDLE_VALUE, "block profile replacement for failure test");
        auto editor = [&] { draw_editor(f.ui, app, f.ui.theme()); };
        f.click(editor, 480, 475);
        await_profiles(app);
        expect(app.editor_open && app.draft.host == "edited.example" && app.profiles[0].host == profile.host,
               "failed save preserves editor draft and previously committed profile");
        expect(!app.status.empty(), "failed save reports an error");
        if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
        expect(store.load()[0].host == profile.host, "failed save leaves disk profile unchanged");
        expect(commit_profile(app, app.draft, 0) && store.load()[0].host == "edited.example",
               "retry persists edited profile");
        expect(save_download_dir(temporary_home.root.string()) && load_download_dir() == temporary_home.root.string(),
               "download preference atomically round trips");
        std::string error;
        expect(ensure_ssh_config(ssh_config_path(), &error), "missing ssh config gets a template");
        expect(sshc::atomic_write_file(ssh_config_path(), "# original\n", &error), "prepare ssh config");
        expect(ensure_ssh_config(ssh_config_path(), &error) && read_text_file(ssh_config_path()) == "# original\n",
               "opening existing config preserves exact file contents");
        app.editor_open = false;
        std::string opened;
        const auto opener = [&](const std::string& target, std::string*) { opened = target; return true; };
        expect(open_config_file(app, ssh_config_path(), opener) && opened == ssh_config_path() && !app.modal_open(),
               "config opens the actual file externally without an embedded editor");
        expect(read_text_file(ssh_config_path()) == "# original\n", "external opening does not rewrite config");
        expect(!open_config_file(app, ssh_config_path(), [](const std::string&, std::string* why) {
            *why = "editor launch failed"; return false;
        }) && app.status == "editor launch failed", "external editor failure is visible");
        const auto directory = temporary_home.root / "not-a-file";
        std::filesystem::create_directory(directory);
        opened.clear();
        expect(!open_config_file(app, directory.u8string(), opener) && opened.empty(),
               "invalid config path does not launch an editor");
        g_block_input = false;
    }
    std::string password;
    bool reveal = false;
    const Rect box(40, 40, 240, 30);
    auto draw = [&] { password_field(f.ui, f.ui.theme(), &password, &reveal, box); };
    f.frame(draw);
    f.click(draw, 60, 55);
    aino::Input typed;
    typed.text_input = "密钥😀";
    f.frame(draw, typed);
    expect(password == "密钥😀", "password accepts UTF-8");
    f.key(draw, aino::KEY_BACKSPACE);
    expect(password == "密钥", "backspace removes a whole Unicode character");
    f.key(draw, 'A', true);
    // 与真实输入间隔一致：组合键后的短暂 WM_CHAR 抑制结束后再输入。
    for (int i = 0; i < 10; ++i) f.frame(draw);
    typed.text_input = "替换";
    f.frame(draw, typed);
    expect(password == "替换", "selection replaces password");
    f.key(draw, 'Z', true);
    expect(password == "密钥", "password supports undo");
    f.click(draw, 266, 55);
    expect(reveal && password == "密钥", "eye reveals without modifying password");
    f.click(draw, 266, 55);
    expect(!reveal && password == "密钥", "eye hides without modifying password");
    std::string clipboard;
    f.ui.impl->get_clipboard_async = [&](auto complete) { complete(std::string("粘贴")); };
    f.ui.impl->try_set_clipboard = [&](const std::string& value) { clipboard = value; return true; };
    f.click(draw, 60, 55);
    f.key(draw, 'A', true);
    f.key(draw, 'V', true);
    expect(password == "粘贴", "password supports paste");
    f.key(draw, 'A', true);
    f.key(draw, 'C', true);
    expect(clipboard.empty(), "secret input does not copy password");
    int clicks = 0;
    auto button = [&] {
        if (dlg_button(f.ui, "连接", Rect(40, 120, 100, 28), Btn::Primary)) ++clicks;
    };
    g_block_input = true;
    f.click(button, 80, 134);
    expect(clicks == 0, "modal blocks underlying native button");
    g_block_input = false;
    f.click(button, 80, 134);
    expect(clicks == 1, "native dialog button activates after unblock");
    auto tool = [&] {
        if (tool_button(f.ui, "删除", Rect(40, 180, 100, 28), true)) ++clicks;
    };
    g_block_input = true;
    f.click(tool, 80, 194);
    expect(clicks == 1, "modal blocks underlying tool button");
    g_block_input = false;
    {
        App app;
        for (const char* title : {"one", "two", "three"}) {
            auto session = std::make_shared<Session>();
            session->title = title;
            app.tabs.push_back(session);
        }
        app.active = 0;
        auto tabs = [&] { draw_tabs(f.ui, app, f.ui.theme(), {0, 0, 960, 40}); };
        const float first_w = f.ui.text_width("one", 12.5f, 500) + 70.0f;
        f.click(tabs, 96 + first_w + 25, 20);
        expect(app.active == 1 && !app.show_start, "native tabs return from home to selected session");
        expect(app.tabs[1]->term_focus, "selecting a session tab returns keyboard focus to its terminal");
        const auto selected = app.tabs[1];
        g_block_input = true;
        f.click(tabs, 118, 20);
        f.click(tabs, 96 + first_w - 15, 20);
        f.click(tabs, 936, 20);
        expect(app.active == 1 && app.tabs.size() == 3 && !app.show_start,
               "modal blocks tab selection, close and new controls");
        g_block_input = false;
        f.click(tabs, 96 + first_w - 15, 20);
        expect(app.tabs.size() == 2 && app.active == 0 && app.tabs[0] == selected,
               "closing earlier tab preserves the selected session");
        f.click(tabs, 936, 20);
        expect(app.show_start && app.tabs.size() == 2, "native new button opens home without closing sessions");
        f.click(tabs, 118, 20);
        expect(!app.show_start && app.tabs[app.active] == selected, "selected session remains reachable from home");
        const float second_w = f.ui.text_width("two", 12.5f, 500) + 70.0f;
        f.click(tabs, 96 + second_w - 15, 20);
        expect(app.tabs.size() == 1 && app.active == 0 && !app.show_start,
               "closing active tab selects remaining session");
        const float last_w = f.ui.text_width("three", 12.5f, 500) + 70.0f;
        f.click(tabs, 96 + last_w - 15, 20);
        expect(app.tabs.empty() && app.active == -1 && app.show_start, "last native tab closes safely to home");
        for (int i = 0; i < 9; ++i) {
            auto session = std::make_shared<Session>();
            session->title = std::string(80, 'x') + std::to_string(i);
            app.tabs.push_back(session);
        }
        app.active = 8;
        app.show_start = false;
        f.frame(tabs);
        f.click(tabs, 936, 20);
        expect(app.show_start && app.tabs.size() == 9, "overflow tabs leave new button reachable");
        app.shutdown_all();
    }
    {
        App app;
        for (int i = 0; i < 12; ++i) {
            Profile p;
            p.name = "Development " + std::to_string(i + 1);
            p.host = "server.example.com";
            p.user = "demo";
            p.src = i < 10 ? 0 : 1;
            app.profiles.push_back(p);
        }
        auto toolbar = [&] { draw_toolbar(f.ui, app, f.ui.theme()); };
        g_block_input = true;
        f.click(toolbar, 216, 28);
        expect(!app.editor_open, "workspace toolbar respects modal blocking");
        g_block_input = false;
        f.click(toolbar, 216, 28);
        expect(app.editor_open && app.editing == -1, "toolbar opens a new connection editor");
        app.editor_open = false;
        auto home = [&] { draw_workspace(f.ui, app, f.ui.theme()); };
        f.frame(home);
        const auto layout = workspace_layout(f.ui, app);
        const float card_right = layout.content.right() - 28;
        const float row_middle = layout.content.y + 108 + 8 + 38 + 38;
        f.click(home, card_right - 120, row_middle);
        expect(app.editor_open && app.editing == 0 && app.draft.host == "server.example.com",
               "grouped row edits the correct profile");
        app.editor_open = false;
        f.click(home, card_right - 194, row_middle);
        expect(app.ask_open && app.ask_index == 0, "grouped row connects the correct profile");
        app.ask_open = false;
        f.frame(home);
        aino::Input wheel;
        wheel.mouse = {600, 400};
        wheel.wheel = -1000;
        f.frame(home, wheel);
        const Rect list(layout.content.x, layout.content.y + 108, layout.content.w, layout.content.h - 108);
        expect(f.ui.scroll_offset(list) > 0, "long connection groups scroll");
        expect(app.profiles.size() == 12 && app.profiles.back().src == 1,
               "grouping and scrolling preserve profiles and sources");
        expect(matches_profile(app.profiles.front(), "SERVER.EXAMPLE") && matches_profile(app.profiles.front(), "development"),
               "connection search matches host and name without ASCII case sensitivity");
        const auto wrapped = wrap_text(f.ui, std::string(180, 'w') + "中文主机名称", 12, 120);
        bool fits = wrapped.size() > 1;
        for (const auto& line : wrapped) fits = fits && f.ui.text_width(line, 12) <= 120.1f;
        expect(fits, "long Latin and CJK labels wrap within measured width");
        app.profile_filter = "server";
        f.click(home, 28, 28);
        expect(!app.sidebar_open && workspace_layout(f.ui, app).content.x == 0 && app.profiles.size() == 12,
               "collapsing sidebar expands workspace without resetting connections");
        f.click(home, 28, 28);
        expect(app.sidebar_open && app.profile_filter == "server", "expanding sidebar preserves search state");
        app.profile_filter.clear();
        app.sidebar_page = 1;
        f.frame(home);
        expect(app.tabs.empty(), "opening remote files without a session does not create a connection");
        app.sidebar_page = 0;
        f.frame(home);
        const float original_sidebar = app.sidebar_width;
        aino::Input drag;
        drag.mouse = {original_sidebar + 3.5f, 300};
        drag.down[0] = drag.pressed[0] = true;
        f.frame(home, drag);
        drag.pressed[0] = false;
        drag.mouse.x = 412;
        f.frame(home, drag);
        drag.down[0] = false;
        drag.released[0] = true;
        f.frame(home, drag);
        expect(app.sidebar_width > original_sidebar + 50 && workspace_layout(f.ui, app).content.w >= 460,
               "native splitter resizes sidebar while protecting terminal width");
        app.sidebar_width = original_sidebar;
        if (const char* path = std::getenv("AINO_SSH_UI_SHOT")) {
            // 离线样本用于人工查看，不读取用户配置或建立连接。
            app.profiles.resize(4);
            app.profiles.back().src = 1;
            f.ui.set_theme(aino::Theme::dark());
            f.frame(home);
            GdiFlush();
            BITMAPFILEHEADER file{};
            BITMAPINFOHEADER info{};
            info.biSize = sizeof(info);
            info.biWidth = f.canvas.w;
            info.biHeight = -f.canvas.h;
            info.biPlanes = 1;
            info.biBitCount = 32;
            file.bfType = 0x4d42;
            file.bfOffBits = sizeof(file) + sizeof(info);
            file.bfSize = file.bfOffBits + f.canvas.stride * f.canvas.h;
            if (FILE* out = std::fopen(path, "wb")) {
                std::fwrite(&file, sizeof(file), 1, out);
                std::fwrite(&info, sizeof(info), 1, out);
                std::fwrite(f.canvas.px, f.canvas.stride * f.canvas.h, 1, out);
                std::fclose(out);
            }
        }
    }
    {
        App app;
        auto session = std::make_shared<Session>();
        session->ui_scope = 100;
        session->title = "retained session";
        session->host = "host.example";
        session->user = "demo";
        session->sftp_path = "/home/demo";
        const std::string output = "retained terminal contents";
        session->term.feed(output.data(), output.size());
        for (int i = 0; i < 40; ++i) {
            Entry entry;
            entry.name = "file-" + std::to_string(i) + ".txt";
            session->entries.push_back(entry);
        }
        app.tabs.push_back(session);
        app.active = 0;
        app.show_start = false;
        app.sidebar_page = 1;
        auto workspace = [&] { draw_workspace(f.ui, app, f.ui.theme()); };
        f.frame(workspace);
        const float before_width = session->r_term.w;
        f.click(workspace, 28, 28);
        expect(!app.sidebar_open && session->r_term.w > before_width && app.tabs[0] == session &&
               session->term.line_text(0).find("retained terminal contents") != std::string::npos,
               "terminal expands without resetting session or terminal output");
        f.click(workspace, 28, 28);
        aino::Input wheel;
        wheel.mouse = {150, 300};
        wheel.wheel = -1000;
        f.frame(workspace, wheel);
        const auto rows = sftp_rows(f.ui, *session, session->r_list.w - 10);
        f.click(workspace, 120, session->r_list.bottom() - 8 - rows.back().height * .5f);
        expect(session->sel == int(session->entries.size()), "last remote file remains reachable above fixed actions");
        const float sidebar = app.sidebar_width;
        app.editor_open = true;
        aino::Input drag;
        drag.mouse = {sidebar + 3.5f, 300};
        drag.down[0] = drag.pressed[0] = true;
        f.frame(workspace, drag);
        drag.pressed[0] = false;
        drag.mouse.x += 60;
        f.frame(workspace, drag);
        expect(app.sidebar_width == sidebar && app.tabs.size() == 1,
               "modal blocks splitter changes and underlying session actions");
        app.editor_open = false;
        g_block_input = false;
        app.shutdown_all();
    }
    if (argc > 1 && std::string(argv[1]) == "--local-transfer") {
        Session session;
        std::string error;
        const int port = argc > 2 ? std::atoi(argv[2]) : 2222;
        const bool connected = session.engine.connect("127.0.0.1", port, "demo", "demo", "", &error);
        expect(connected, "local SSH connection");
        if (!connected) { std::printf("%s\n", error.c_str()); return 1; }
        expect(session.engine.open_shell(80, 24, &error), "local shell opens");
        session.engine.start_reader();
        expect(session.engine.open_sftp(&error), "local SFTP opens");
        std::string body(1024 * 1024, '\0');
        for (size_t i = 0; i < body.size(); ++i) body[i] = char(i % 251);
        const std::string local = "build/session-upload.bin", back = "build/session-download.bin";
        { std::ofstream out(local, std::ios::binary); out.write(body.data(), body.size()); }
        auto wait_transfer = [&] {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (session.xfer_running && std::chrono::steady_clock::now() < end)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return !session.xfer_running;
        };
        expect(start_transfer(session, true, local, "/session-probe.bin", nullptr), "upload starts");
        auto listing = std::async(std::launch::async, [&] {
            std::vector<Entry> entries;
            std::string list_error;
            return session.engine.list("/", &entries, &list_error);
        });
        session.engine.request_pty_resize(90, 28);
        session.engine.request_pty_resize(100, 32);
        expect(wait_transfer(), "upload completes without UI frames");
        expect(listing.get(), "directory commands and transfer share the I/O owner");
        auto transfer = session.transfer_snapshot();
        expect(transfer.finished && transfer.error.empty() && transfer.done == body.size(),
               "upload snapshot has exact byte count");
        const auto resize_end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (session.engine.pty_cols() != 100 && std::chrono::steady_clock::now() < resize_end)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        expect(session.engine.pty_cols() == 100 && session.engine.pty_rows() == 32,
               "background reader applies latest PTY size");
        expect(start_transfer(session, false, back, "/session-probe.bin", nullptr), "download starts");
        expect(wait_transfer(), "download completes without UI frames");
        { std::ifstream in(back, std::ios::binary);
          std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
          expect(got == body, "download exactly matches upload"); }
        session.engine.unlink("/missing-probe.bin", &error);
        expect(start_transfer(session, false, back, "/missing-probe.bin", nullptr), "missing download starts");
        expect(wait_transfer() && !session.transfer_snapshot().error.empty(), "missing remote reports error");
        expect(start_transfer(session, true, local, "/missing-probe/file.bin", nullptr), "invalid target starts");
        expect(wait_transfer() && !session.transfer_snapshot().error.empty(), "invalid target reports error");
        expect(!session.engine.transfer_snapshot().resources_open,
               "failed setup closes transfer handles");
        expect(start_transfer(session, false, "build/missing-probe/file.bin", "/session-probe.bin", nullptr),
               "unwritable local target starts");
        expect(wait_transfer() && !session.transfer_snapshot().error.empty(), "local open failure reports error");
        expect(!session.engine.transfer_snapshot().resources_open, "local failure closes remote handle");
        expect(start_transfer(session, true, local, "/session-cancel.bin", nullptr), "cancel transfer starts");
        const auto cancel_start = std::chrono::steady_clock::now();
        session.xfer_cancel = true;
        session.engine.request_transfer_cancel();
        expect(wait_transfer() && session.transfer_snapshot().error == "已取消", "transfer cancels in background");
        expect(std::chrono::steady_clock::now() - cancel_start < std::chrono::seconds(3),
               "cancel wakes the I/O owner promptly on the local server");
        // 成功提交后再取消不能改写成功结果。此段直接使用 Engine，保留 finalized 状态。
        session.engine.start_upload(local, "/session-finalized.bin");
        const auto finish_end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (session.engine.transfer_busy() && std::chrono::steady_clock::now() < finish_end)
            session.engine.xfer_step();
        expect(!session.engine.transfer_busy() && session.engine.transfer_snapshot().error.empty(), "direct upload commits");
        session.engine.cancel_transfer();
        expect(session.engine.transfer_snapshot().error.empty(), "late cancel preserves committed success");
        session.engine.clear_transfer();
        session.engine.send("unicode\r");
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        update_session(session);
        expect(!session.engine.has_output(), "hidden session output is consumed");
        std::string screen;
        for (int row = 0; row < session.term.total_lines(); ++row) screen += session.term.line_text(row);
        expect(screen.find("你好，世界！") != std::string::npos, "hidden terminal processes UTF-8 output");
        expect(start_transfer(session, true, local, "/session-shutdown.bin", nullptr), "shutdown transfer starts");
        session.shutdown();
        expect(!session.xfer_running && !session.engine.connected(), "shutdown joins worker before disconnect");
    }
#elif defined(AINO_PROBE_POMODORO)
    (void)argc; (void)argv;
    const auto start = Clock::time_point{};
    auto after = [&](int seconds) { return start + std::chrono::seconds(seconds); };
    Pomodoro timer;
    expect(!timer.running && timer.remaining == 1500, "timer starts paused at 25 minutes");
    timer.toggle(start);
    expect(timer.running, "start begins countdown");
    timer.update(after(100));
    expect(timer.remaining == 1400, "late frame uses elapsed clock time");
    timer.toggle(after(100));
    timer.update(after(1000));
    expect(!timer.running && timer.remaining == 1400, "pause freezes remaining time");
    timer.toggle(after(1000));
    timer.update(after(1001));
    expect(timer.running && timer.remaining == 1399, "resume preserves remaining time");
    timer.select(0);
    expect(timer.running && timer.remaining == 1399, "reselecting active mode preserves timer");
    timer.select(1);
    expect(!timer.running && timer.remaining == 300, "short break starts paused at five minutes");
    timer.select(2);
    expect(timer.remaining == 900, "long break uses fifteen minutes");
    timer.minutes[2] = 20;
    timer.reset();
    expect(timer.remaining == 1200, "reset uses configured duration");
    timer.toggle(start);
    timer.update(after(1201));
    expect(!timer.running && timer.remaining == 0 && timer.completed == 0,
           "break completion stops without counting a focus session");
    timer.select(0);
    timer.toggle(start);
    timer.update(after(1501));
    expect(!timer.running && timer.remaining == 0 && timer.completed == 1,
           "focus completion stops and counts once");
    timer.update(after(1600));
    expect(timer.completed == 1, "completed session cannot be counted twice");
    timer.toggle(after(1600));
    expect(timer.running && timer.remaining == 1500, "completed timer can restart");
    timer.reset();
    expect(!timer.running && timer.remaining == 1500 && timer.completed == 1,
           "reset preserves completed sessions");

    bool dark = false;
    auto now = start;
    auto draw = [&] { draw_pomodoro(f.ui, timer, dark, now); };
    f.frame(draw);
    expect(!f.ui.animating(), "idle timer does not enable continuous animation");
    f.click(draw, 630, 432);
    expect(timer.running, "start button begins countdown");
    f.click(draw, 885, 578);
    expect(timer.minutes[0] == 25, "duration control is disabled while running");
    now = after(2);
    f.click(draw, 630, 432);
    expect(!timer.running && timer.remaining == 1498, "pause button freezes countdown");
    f.click(draw, 885, 578);
    expect(timer.minutes[0] == 26 && timer.remaining == 1560, "stepper updates and resets duration");
    f.click(draw, 630, 432);
    f.click(draw, 520, 432);
    expect(!timer.running && timer.remaining == 1560, "reset button stops running timer");
    f.click(draw, 80, 147);
    expect(timer.mode == 1 && timer.remaining == 300, "sidebar selects short break");
    f.click(draw, 630, 432);
    now = after(12);
    f.click(draw, 80, 147);
    expect(timer.running && timer.remaining == 290, "active sidebar item does not reset countdown");
    f.click(draw, 80, 178);
    expect(timer.mode == 2 && !timer.running && timer.remaining == 1200,
           "switching sidebar mode stops and restores its duration");
    f.click(draw, 924, 30);
    expect(dark, "appearance button switches to dark theme");
    f.ui.set_theme(aino::Theme::dark());
    f.frame(draw);
    f.click(draw, 924, 30);
    expect(!dark, "appearance button returns to light theme");
    f.click(draw, 630, 432);
    expect(!f.ui.animating(), "running countdown does not enable continuous animation");
#else
    (void)argc; (void)argv;
    UiState st;
    auto draw = [&] { draw_sidebar(f.ui, st, f.ui.theme()); };
    const Rect list(0, 55, 232, 475);
    for (int cat = 0; cat < kCustomCat; ++cat) {
        st.app.cat = cat;
        st.app.sel = 0;
        st.refresh();
        f.frame(draw);
        expect(f.ui.scroll_offset(list) == 0, "category starts at top");
        aino::Input wheel;
        wheel.mouse = {100, 200};
        wheel.wheel = -1000;
        f.frame(draw, wheel);
        const float offset = f.ui.scroll_offset(list);
        const int last = int(st.presets.size()) - 1;
        const float cy = 65 + 27.f * last - offset + 13;
        f.click(draw, 100, cy);
        expect(st.app.sel == last, "last preset remains reachable at minimum window size");
        const int selected = st.app.sel;
        f.click(draw, 20, 610);
        expect(st.app.sel == selected, "footer cannot activate a clipped list item");
    }
    // 追加预设以覆盖列表溢出和末项点击。
    while (st.presets.size() < 40) {
        Preset copy = st.presets.front();
        copy.name += std::to_string(st.presets.size());
        st.presets.push_back(copy);
    }
    f.frame(draw);
    aino::Input wheel;
    wheel.mouse = {100, 200};
    wheel.wheel = -1000;
    f.frame(draw, wheel);
    const float offset = f.ui.scroll_offset(list);
    expect(offset > 0, "long preset list scrolls");
    f.click(draw, 100, 65 + 27.f * 39 - offset + 13);
    expect(st.app.sel == 39, "last item in long list is reachable");
    const bool dark = st.app.dark;
    f.click(draw, 188, 567);
    expect(st.app.dark != dark, "theme toggle stays outside list clipping");
    st.app.cat = kCustomCat;
    f.frame(draw);
    expect(f.ui.scroll_offset(list) == 0, "custom hints reset scroll position");

    UiState plot;
    plot.refresh();
    plot.reset_params();
    expect(!plot.app.anim, "viewer starts paused");
    Rect card(254, 96, 684, 300);
    auto draw_plot_only = [&] { draw_plot(f.ui, plot, card, f.ui.theme()); };
    static int evaluations = 0;
    plot.presets[0].curve = [](float x, const float* p, float t) {
        ++evaluations;
        return std::sin(x * p[0] + t);
    };
    f.frame(draw_plot_only);
    expect(evaluations > 64, "first plot samples curve");
    int before = evaluations;
    aino::Input hover;
    hover.mouse = {500, 200};
    f.frame(draw_plot_only, hover);
    expect(evaluations - before <= 1, "crosshair reuses curve samples");
    before = evaluations;
    f.ui.set_theme(aino::Theme::dark());
    f.frame(draw_plot_only);
    expect(evaluations == before, "theme change reuses samples");
    auto changed = [&](auto change, const char* message) {
        const int count = evaluations;
        change();
        f.frame(draw_plot_only);
        expect(evaluations > count + 64, message);
    };
    changed([&] { plot.app.p[0] += 0.25f; }, "parameter invalidates samples");
    changed([&] { plot.app.zoom *= 0.9f; }, "zoom invalidates samples");
    changed([&] { plot.app.cx += 0.2f; }, "pan invalidates samples");
    changed([&] { plot.app.t += 0.1f; }, "time invalidates samples");
    changed([&] { card.w -= 20; }, "plot size invalidates samples");
    changed([&] { plot.app.deriv = true; }, "derivative toggle invalidates samples");
    expect(!plot.plot_cache.samples.derivative.empty(), "derivative samples are populated");

    plot.app.cat = kCustomCat;
    plot.refresh();
    for (int mode = 0; mode < 5; ++mode) {
        plot.app.custom_mode = mode;
        plot.app.custom_src = "sin(";
        f.frame(draw_plot_only, hover);
        expect(!plot.app.prog.ok && !plot.plot_cache.valid,
               "invalid custom formula is safe with crosshair");
    }
    plot.app.custom_mode = 1;
    plot.app.custom_src = "cos(u)";
    plot.app.custom_src2 = "sin(";
    f.frame(draw_plot_only, hover);
    expect(plot.app.prog.ok && !plot.app.prog2.ok && !plot.plot_cache.valid,
           "invalid second parameter formula is safe");
    plot.app.custom_mode = 0;
    plot.app.custom_src = "sin(x)";
    f.frame(draw_plot_only);
    const auto samples = plot.plot_cache.samples.points;
    plot.app.custom_src = "cos(x)";
    f.frame(draw_plot_only);
    const auto& updated = plot.plot_cache.samples.points;
    expect(!updated.empty() && samples.front().y != updated.front().y,
           "custom source invalidates samples");

    const auto valid_points = plot.plot_cache.samples.points;
    plot.app.custom_src = "sin(";
    f.frame(draw_plot_only);
    expect(!plot.app.prog.ok && plot.plot_cache.valid, "invalid draft retains previous valid plot");
    expect(plot.plot_cache.samples.points.size() == valid_points.size() &&
               plot.plot_cache.samples.points.front().y == valid_points.front().y,
           "invalid draft retains geometry");
    plot.app.custom_src = "cos(x)";
    f.frame(draw_plot_only);
    plot.save_reference = true;
    f.frame(draw_plot_only);
    expect(plot.references.size() == 1 && !plot.references[0].points.empty(),
           "reference stores world-space snapshot");
    const auto reference_point = plot.references[0].points.front();
    plot.app.p[0] += .5f;
    f.frame(draw_plot_only);
    expect(plot.references[0].points.front().x == reference_point.x &&
               plot.references[0].points.front().y == reference_point.y,
           "parameter edit preserves frozen reference");
    for (int i = 0; i < 4; ++i) {
        plot.save_reference = true;
        f.frame(draw_plot_only);
    }
    expect(plot.references.size() == 3, "reference storage is bounded");

    std::vector<aino::Vec2> discontinuous;
    sample_path(
        -1, 1, 127,
        [](float x) {
            return aino::Vec2(x, 100 / x);
        },
        discontinuous);
    bool bridge = false;
    for (size_t i = 1; i < discontinuous.size(); ++i)
        if (std::isfinite(discontinuous[i - 1].y) && std::isfinite(discontinuous[i].y) &&
            discontinuous[i - 1].x < 0 && discontinuous[i].x > 0)
            bridge = true;
    expect(!bridge, "adaptive sampling splits finite endpoints around a pole");
    Grid undefined;
    undefined.nx = undefined.ny = 1;
    undefined.v = {-1, 1, std::numeric_limits<float>::quiet_NaN(), 1};
    int segments = 0;
    marching(undefined, 0, [&](float, float, float, float) {
        ++segments;
    });
    expect(segments == 0, "undefined cells cannot create false contours");
    expect(field_fraction(3e38f, -3e38f, 3e38f) == 1 && field_fraction(5, 5, 5) == .5f,
           "field normalization handles extremes and constants");
    fx::Program invalid_equation;
    fx::compile("x = sin(", invalid_equation);
    expect(!invalid_equation.ok && invalid_equation.error_offset <= 8,
           "equation errors map into original source");

    UiState paired;
    paired.app.cat = kCustomCat;
    paired.app.custom_mode = 1;
    paired.app.custom_src = "cos(u)";
    paired.app.custom_src2 = "sin(u)";
    auto paired_plot = [&] {
        draw_plot(f.ui, paired, card, f.ui.theme());
    };
    f.frame(paired_plot);
    const auto pair_formula = paired.plot_cache.formula;
    paired.app.custom_src = "2*cos(u)";
    paired.app.custom_src2 = "sin(";
    f.frame(paired_plot);
    expect(paired.plot_cache.formula == pair_formula && paired.app.valid_prog[1].ok,
           "invalid second coordinate preserves complete valid parameter pair");

    Preset placeholder;
    auto editor = [&] {
        draw_plot_only();
        draw_controls(f.ui, plot, Rect(254, 410, 684, 220), f.ui.theme(), Kind::Curve, placeholder);
    };
    f.click(editor, 420, 440);
    expect(f.ui.focused_id() != nullptr, "formula input receives focus");
    f.key(editor, aino::KEY_SPACE);
    expect(!plot.app.anim, "space in formula does not start playback");
    plot.app.zoom = 2;
    f.key(editor, 'R');
    expect(plot.app.zoom == 2, "R in formula does not reset view");
    f.click(editor, 500, 200);
    f.key(editor, aino::KEY_SPACE);
    expect(plot.app.anim, "space toggles playback after focusing plot");
    f.key(editor, 'R', true);
    expect(plot.app.zoom == 2, "Ctrl+R does not reset view");
    aino::Input quick_ctrl;
    quick_ctrl.key_pressed['R'] = true;
    quick_ctrl.key_ctrl['R'] = true;
    f.frame(editor, quick_ctrl);
    expect(plot.app.zoom == 2, "released Ctrl still protects key combination");
    f.key(editor, 'R');
    expect(plot.app.zoom == 1, "R resets plot view");
    const float center = plot.app.cx;
    f.key(editor, aino::KEY_RIGHT);
    expect(plot.app.cx > center, "plot focus accepts keyboard pan");
    aino::Input zoom_out;
    zoom_out.text_input = "-";
    f.frame(editor, zoom_out);
    expect(plot.app.zoom > 1, "plot focus accepts keyboard zoom");
    f.key(editor, aino::KEY_TAB);
    const bool animation = plot.app.anim;
    f.key(editor, aino::KEY_SPACE);
    expect(plot.app.anim == animation, "Tab-focused expression owns Space");
    f.click(editor, 500, 200);
    expect(plot.pinned && !plot.pin_text.empty(), "plot click pins readout");
    const auto pin_text = plot.pin_text;
    f.frame(editor, hover);
    expect(plot.pin_text == pin_text, "hover preserves pinned readout");
    f.key(editor, aino::KEY_ESC);
    expect(!plot.pinned, "Escape clears pinned readout");
    f.click(editor, 300, 602);
    const bool focused_toggle = plot.app.anim;
    f.key(editor, aino::KEY_SPACE);
    expect(plot.app.anim != focused_toggle, "focused playback toggle activates exactly once");

    NumericEdit number;
    float precise = 1;
    auto numeric = [&] {
        numeric_input(f.ui, number, precise, {20, 20, 100, 28}, -3, 3);
    };
    f.frame(numeric);
    f.click(numeric, 60, 34);
    number.draft = "2.5";
    f.key(numeric, aino::KEY_ENTER);
    expect(precise == 2.5f, "numeric edit commits exact value on Enter");
    number.draft = "5";
    f.key(numeric, aino::KEY_ENTER);
    expect(precise == 2.5f && number.invalid, "out-of-range numeric draft preserves valid parameter");
    number.draft = "oops";
    f.key(numeric, aino::KEY_ENTER);
    expect(precise == 2.5f && number.invalid, "invalid numeric draft preserves valid parameter");

    for (int cat = 1; cat < kCustomCat; ++cat) {
        UiState cached;
        cached.app.cat = cat;
        cached.refresh();
        cached.reset_params();
        auto& preset = cached.presets[0];
        if (preset.kind == Kind::Param)
            preset.param = [](float u, const float*, float, float& x, float& y) {
                ++evaluations; x = std::cos(u); y = std::sin(u);
            };
        else if (preset.kind == Kind::Polar)
            preset.curve = [](float x, const float*, float) { ++evaluations; return 1 + std::cos(x); };
        else
            preset.field = [](float x, float y, const float*, float) { ++evaluations; return x * y; };
        auto render = [&] { draw_plot(f.ui, cached, card, f.ui.theme()); };
        before = evaluations;
        f.frame(render);
        expect(evaluations > before + 64, "each plot mode populates samples");
        before = evaluations;
        const auto contour_builds = cached.plot_cache.samples.contour_builds;
        const auto contour_count = cached.plot_cache.samples.contours.size();
        f.frame(render, hover);
        expect(evaluations <= before + 2, "each plot mode reuses samples on hover");
        expect(cached.plot_cache.samples.contour_builds == contour_builds &&
                   cached.plot_cache.samples.contours.size() == contour_count,
               "hover reuses extracted contour segments");
        if (preset.kind == Kind::Param) {
            f.click(render, 500, 200);
            expect(cached.pinned && cached.pin_text.find("u ") != std::string::npos,
                   "parametric point readout includes nearest u");
        }
        before = evaluations;
        cached.app.p[1] += 1;
        f.frame(render);
        expect(evaluations > before + 64, "each plot mode refreshes changed parameters");
        if (preset.kind == Kind::Field) {
            before = evaluations;
            cached.app.contour = true;
            f.frame(render);
            expect(evaluations > before + 64, "contour toggle refreshes grid resolution");
            cached.app.auto_range = false;
            cached.app.range_lo = -2;
            cached.app.range_hi = 4;
            f.frame(render);
            expect(cached.plot_cache.samples.zmin == -2 && cached.plot_cache.samples.zmax == 4,
                   "fixed color limits match cached field range");
        }
    }
#endif
#if !defined(AINO_PROBE_SSH) && !defined(AINO_PROBE_POMODORO)
    {
        fx::Program program;
        expect(!fx::compile(std::string(20000, '1'), program), "oversized formula rejected");
        expect(!fx::compile(std::string(300, '-') + "x", program), "deep unary expression rejected");
        expect(!fx::compile(std::string(300, '(') + "x" + std::string(300, ')'), program), "deep expression rejected");
        expect(fx::compile("sin(x)+cos(x)", program), "normal expression accepted after rejected input");
    }
#endif
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
