// The PS5 title's main: where things are, the settings the console needs, then the port's own main (host/main.cpp, built with
// -Dmain=ps2run_main). GPL-3.0-or-later.
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <unistd.h>

extern "C" void prospero_startup_log(const char *message);
extern "C" const char *prospero_state_root();
extern "C" int sceSystemServiceHideSplashScreen();
extern "C" [[noreturn]] void ab_end_title(int status);
int ps2run_main(int argc, char **argv);

namespace {
void set(const char *name, const std::string &value) { setenv(name, value.c_str(), 0); }

std::vector<std::string> lines_of(const std::string &file) {
    std::vector<std::string> out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line[0] != '#') out.push_back(line);
    }
    return out;
}
}

extern "C" int main(int, char **) {
    prospero_startup_log("main: entered");
    int result = 1;
    try {
        const std::string root = prospero_state_root(), data = "/app0/gamedata", user = root + "/userdata", cache = root + "/cache", logs = root + "/logs";
        std::error_code error;
        for (const std::string &folder : {user, cache, logs}) std::filesystem::create_directories(folder, error);
        // the log: one file per start, the one before is kept
        std::filesystem::rename(logs + "/game.log", logs + "/game.previous.log", error);
        std::freopen((logs + "/game.log").c_str(), "w", stderr);
        std::setvbuf(stderr, nullptr, _IOLBF, 4096);
        dup2(fileno(stderr), 1);

        set("HOME", user);
        set("TMPDIR", cache);
        set("PS2_GS", "pcsx2");
        set("PS2_GS_API", "vulkan");
        set("PS2_GS_CACHE", cache);
        set("PS2_KEYS", user + "/keys.ini");
        set("MESA_SHADER_CACHE_DIR", cache + "/radv");
        // A title may not load code it makes itself: no translation while the game runs. What the build did not see is interpreted.
        set("PS2_EE_TIER1", "0");
        set("PS2_VU_CXX", "/nonexistent");
        set("PS2_PRESENT_LOG", "1");  // one line in ten seconds: how fast the game runs and what it waits for
        set("PS2_SLOW_HINT", "0");
        // the settings: what the PC builder wrote, then what the player changed on the settings screen (host/window.cpp reads both; in a mounted
        // image the two are different places)
        set("AB_SETTINGS_FIRST", "/app0/userdata/settings.ini");
        set("AB_SETTINGS_FILE", user + "/settings.ini");
        // 120 Hz where the display takes it (the driver measures it and falls back to 60): a late picture then waits 8 ms, not 16.
        bool fast = true;
        for (const std::string &file : {std::string("/app0/userdata/settings.ini"), user + "/settings.ini", user + "/player.ini"})
            for (const std::string &line : lines_of(file))
                if (line.rfind("AB_OUTPUT_120=", 0) == 0) fast = line.substr(14) != "0";
        if (fast) set("SIMPSONS_VIDEOOUT_120HZ", "1");
        // userdata/env.txt: NAME=value lines, for trying the port's PS2_ switches
        for (const std::string &line : lines_of(user + "/env.txt"))
            if (const auto eq = line.find('='); eq != std::string::npos) setenv(line.substr(0, eq).c_str(), line.c_str() + eq + 1, 1);

        // gamedata/launch.txt, written by the builder: one argument per line, {data} and {user} are the two folders
        std::vector<std::string> args{"/app0/eboot.bin"};
        for (std::string line : lines_of(data + "/launch.txt")) {
            for (const auto &[word, folder] : {std::pair<std::string, std::string>{"{data}", data}, {"{user}", user}})
                if (const auto at = line.find(word); at != std::string::npos) line.replace(at, word.size(), folder);
            args.push_back(line);
        }
        if (args.size() == 1) {
            prospero_startup_log("main: gamedata/launch.txt is missing or empty: build the title again with the PC builder");
            ab_end_title(2);
        }
        std::vector<char *> argv;
        for (std::string &a : args) {
            std::fprintf(stderr, "[ps5] argument %s\n", a.c_str());
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        sceSystemServiceHideSplashScreen();
        prospero_startup_log("main: starting the game");
        result = ps2run_main(static_cast<int>(args.size()), argv.data());
        prospero_startup_log("main: the game returned");
    } catch (const std::exception &e) {
        prospero_startup_log(e.what());
        std::fprintf(stderr, "[ps5] stopped: %s\n", e.what());
    }
    ab_end_title(result);
}
