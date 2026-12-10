#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr char usage[] = R"(Usage: install-paraelio (--local | --global) [--build-dir PATH] [--check]
       install-paraelio --help

  --local           Use $HOME/.local/bin
  --global          Use /usr/local/bin
  --build-dir PATH  Use a packaged build (default: build/package in the checkout)
  --check           Verify the installed files and versions without using the build
)";

const fs::path backendPath = "paraelio-runtime/paraelio-backend";
const fs::path licensePath = "paraelio-runtime/LICENSE";

int usageError(const std::string &message)
{
    std::cerr << "error: " << message << '\n' << usage;
    return 2;
}

class TemporaryPrefix
{
public:
    TemporaryPrefix()
    {
        const char *tmpdir = std::getenv("TMPDIR");
        auto pattern = (fs::absolute(tmpdir && *tmpdir ? tmpdir : "/tmp") /
                        "paraelio-install.XXXXXX").string();
        if (!mkdtemp(pattern.data()))
            throw std::system_error(errno, std::generic_category(), "creating the temporary install prefix");
        path = pattern;
    }

    ~TemporaryPrefix()
    {
        std::error_code error;
        fs::remove_all(path, error);
        if (error)
            std::cerr << "warning: cleaning up " << path.string() << ": " << error.message() << '\n';
    }

    TemporaryPrefix(const TemporaryPrefix &) = delete;
    TemporaryPrefix &operator=(const TemporaryPrefix &) = delete;

    fs::path path;
};

void run(const std::string &step, std::vector<std::string> arguments)
{
    std::vector<char *> argv;
    argv.reserve(arguments.size() + 1);
    for (auto &argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    const pid_t child = fork();
    if (child == -1)
        throw std::system_error(errno, std::generic_category(), step);
    if (child == 0) {
        execvp(argv.front(), argv.data());
        std::perror(argv.front());
        _exit(127);
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1)
        throw std::system_error(errno, std::generic_category(), step);
    if (WIFSIGNALED(status))
        throw std::runtime_error(step + ": terminated by signal " + std::to_string(WTERMSIG(status)));
    if (!WIFEXITED(status))
        throw std::runtime_error(step + ": process did not exit normally");
    if (WEXITSTATUS(status) != 0)
        throw std::runtime_error(step + ": exited with status " + std::to_string(WEXITSTATUS(status)));
}

void validateCache(const fs::path &buildDir)
{
    const auto cache = buildDir / "CMakeCache.txt";
    const auto readError = "reading the build cache: " + cache.string();
    std::error_code error;
    if (!fs::is_regular_file(cache, error))
        throw std::runtime_error(readError);

    std::ifstream stream(cache);
    if (!stream)
        throw std::runtime_error(readError);

    std::string project;
    std::string backend;
    std::string bindir;
    for (std::string line; std::getline(stream, line);) {
        const auto colon = line.find(':');
        const auto equals = line.find('=');
        if (equals == std::string::npos || colon >= equals)
            continue;
        const auto key = line.substr(0, colon);
        if (key == "CMAKE_PROJECT_NAME")
            project = line.substr(equals + 1);
        else if (key == "PARAELIO_BACKEND_DIR")
            backend = line.substr(equals + 1);
        else if (key == "CMAKE_INSTALL_BINDIR")
            bindir = line.substr(equals + 1);
    }
    if (stream.bad())
        throw std::runtime_error(readError);
    if (project != "Paraelio" || backend.empty() || bindir != "bin") {
        throw std::runtime_error("validating " + cache.string() + ": expected a Paraelio Music build with "
                                 "PARAELIO_BACKEND_DIR set and CMAKE_INSTALL_BINDIR=bin");
    }
}

fs::path validateFiles(const std::string &step, const fs::path &directory, bool allowLegacy = false)
{
    std::error_code error;
    auto backend = directory / backendPath;
    if (allowLegacy && fs::symlink_status(backend, error).type() == fs::file_type::not_found)
        backend = directory / "paraelio-runtime/muse-backend";
    for (const auto &executable : {directory / "paraelio", backend}) {
        if (!fs::is_regular_file(executable, error) || access(executable.c_str(), X_OK) != 0)
            throw std::runtime_error(step + ": missing or non-executable file: " + executable.string());
    }
    const auto license = directory / licensePath;
    if (!fs::is_regular_file(license, error) || std::ifstream(license, std::ios::binary).peek() == EOF)
        throw std::runtime_error(step + ": missing, unreadable or empty license: " + license.string());
    return backend;
}

void copyFile(const fs::path &source, const fs::path &target, const char *permissions, bool global)
{
    std::vector<std::string> command{"install", "-D", "-m", permissions, "-T", "--",
                                     source.string(), target.string()};
    if (global) {
        auto parent = target.parent_path();
        std::error_code error;
        while (!fs::exists(fs::symlink_status(parent, error)))
            parent = parent.parent_path();
        if (fs::is_directory(parent, error) && access(parent.c_str(), W_OK | X_OK) != 0)
            command.insert(command.begin(), "sudo");
    }
    run("copying " + target.string(), command);
}

void install(const fs::path &buildDir, const fs::path &destination, bool global)
{
    validateCache(buildDir);
    const TemporaryPrefix stage;
    run("staging the Paraelio Music build: " + buildDir.string(),
        {"env", "-u", "DESTDIR", "cmake", "--install", buildDir.string(), "--prefix", stage.path.string()});

    const auto bin = stage.path / "bin";
    validateFiles("validating staged files", bin);
    copyFile(bin / backendPath, destination / backendPath, "755", global);
    copyFile(bin / licensePath, destination / licensePath, "644", global);
    copyFile(bin / "paraelio", destination / "paraelio", "755", global);
}

} // namespace

int main(int argc, char *argv[])
{
    std::string mode;
    fs::path buildDir;
    bool check = false;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--help") {
            std::cout << usage;
            return 0;
        }
        if (argument == "--local" || argument == "--global") {
            if (!mode.empty())
                return usageError("specify exactly one of --local or --global");
            mode = argument;
        } else if (argument == "--build-dir") {
            const std::string path = index + 1 < argc ? argv[++index] : "";
            if (path.empty() || path.rfind("--", 0) == 0)
                return usageError("--build-dir requires a path");
            buildDir = path;
        } else if (argument == "--check") {
            check = true;
        } else {
            return usageError("unknown option: " + argument);
        }
    }
    if (mode.empty())
        return usageError("specify exactly one of --local or --global");

    try {
        const bool global = mode == "--global";
        fs::path destination = "/usr/local/bin";
        if (!global) {
            const char *home = std::getenv("HOME");
            if (!home || !*home)
                throw std::runtime_error("choosing the local destination: HOME is unset or empty");
            destination = fs::path(home) / ".local/bin";
        }
        if (!check) {
            if (buildDir.empty())
                buildDir = fs::absolute(__FILE__).parent_path().parent_path() / "build/package";
            install(buildDir, destination, global);
        }

        const auto backend = validateFiles("validating installed files", destination, check).string();
        const auto launcher = (destination / "paraelio").string();
        run("running " + launcher + " --version", {"env", "QT_QPA_PLATFORM=offscreen", launcher, "--version"});
        run("running " + backend + " --version", {backend, "--version"});
        std::cout << (check ? "Verified" : "Installed") << " Paraelio Music at " << launcher << '\n';
    } catch (const std::exception &error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
