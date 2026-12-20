#include <string>
#include <vector>
#include <map>
#include <sstream>
#include <iostream>
#include <cstdio>
#include <iomanip>
#include <algorithm>
#include <regex>

#include "nlohmann/json.hpp"
using json = nlohmann::json;

// #define F_CORE_DEBUG 1

// Control outputs

const std::string RESET  = "\033[0m";
const std::string RED    = "\033[31m";
const std::string GREEN  = "\033[32m";
const std::string YELLOW = "\033[33m";
const std::string WHITE  = "\033[37m";

size_t maxIdLen = 0;
size_t maxVersionLen = 0;
bool g_noColor = false;
bool g_jsonOutput = false;
size_t g_maxComponentIdLen = 0;  // Global max length for all component IDs (for consistent column alignment)


struct FlatInfo
{
    std::string name;      // Anzeigename
    std::string id;        // Flatpak-ID
    std::string version;   // Version
    std::string branch;    // Zweig (stable, 23.08, etc.)
    std::string source;    // Ursprung (flathub, system, user)
    size_t      size;      // installed size
    int count = 0;
};

struct AppRuntimeEnv
{
    std::string runtimeId;
    std::string runtimeVersion;
    std::string sdkId;
    std::string sdkVersion;
};

struct FlatRuntime : public FlatInfo {

};

struct FlatExtension : public FlatInfo
{

};

struct FlatApp : public FlatInfo
{
    FlatRuntime   * runtime = nullptr;      // Laufzeitumgebung
    FlatRuntime   * sdk     = nullptr;      // SDK
    std::vector<FlatExtension> extensions;  // Erweiterungen
};


struct Config {
    bool noColor = false;
    bool jsonRuntimes = false;
    bool jsonApps = false;
    bool removeUnusedNvidia = false;
};

///
/// \brief parseCommandLine
/// \param argc
/// \param argv
/// \return
///
Config parseCommandLine(int argc, char** argv)
{
    Config cfg;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];

        if (arg == "--no-color") {
            cfg.noColor = true;
        }
        else if (arg == "--json") {
            // global JSON mode: both runtimes + apps
            cfg.jsonRuntimes = true;
            cfg.jsonApps = true;
        }
        else if (arg == "--json-runtimes") {
            cfg.jsonRuntimes = true;
        }
        else if (arg == "--json-apps") {
            cfg.jsonApps = true;
        }
        else if (arg == "--remove-unused-nvidia") {
            cfg.removeUnusedNvidia = true;
        }
        else if (arg == "--help") {
            std::cout <<
                "Usage: flatpak-analyzer [options]\n"
                "Options:\n"
                "  --no-color               Disable colored output\n"
                "  --json                   JSON output for apps and runtimes\n"
                "  --json-runtimes          JSON output for runtimes only\n"
                "  --json-apps              JSON output for apps only\n"
                "  --remove-unused-nvidia   Remove unused NVIDIA runtimes\n"
                "  --help                   Show this help\n";
            exit(0);
        }
        else {
            std::cerr << "Unknown option: " << arg << "\n";
            exit(1);
        }
    }

    return cfg;
}

///
/// \brief colorForComment
/// \param comment
/// \return
///
std::string colorForComment(const std::string & comment)
{
    if (g_noColor)
        return ""; // no color

    if (comment.find("required") != std::string::npos ||
        comment.find("in use") != std::string::npos)
        return GREEN;

    if (comment.find("optional") != std::string::npos)
        return YELLOW;

    if (comment.find("removable") != std::string::npos)
        return RED;

    return WHITE;
}

std::string resetIfColor()
{
    return g_noColor ? "" : RESET;
}

///
/// \brief Run flatpak command
/// \param cmd
/// \return
///
std::string runCommand(const std::string& cmd)
{
    std::string result;
    // Locale auf C setzen, damit Flatpak englisch ausgibt
    std::string fullCmd = "LANG=C LC_ALL=C " + cmd;

    FILE* pipe = popen(fullCmd.c_str(), "r");
    if (!pipe) return result;

    char buffer[256];
    while (fgets(buffer, sizeof(buffer), pipe)) {
        result += buffer;
    }
    pclose(pipe);
    return result;
}

void printField(const std::string & label, const std::string & value, int width = 12)
{
    std::cout << "  " << std::left << std::setw(width) << label << value << "\n";
}

std::string pad(const std::string & s, int width)
{
    if (s.size() >= width) return s;
    return s + std::string(width - s.size(), ' ');
}

void split(const std::string & line,std::vector<std::string> & words)
{
    std::string::size_type a = 0, e;
    while ( (a = line.find_first_not_of( " ", a)) != std::string::npos)
    {
        e = line.find_first_of( " ", a);
        if (e != std::string::npos)
        {
            words.push_back( line.substr( a, e-a));
            a = e +1;
        }
        else
        {
            words.push_back( line.substr( a));
            break;
        }
    }
};

///
/// \brief Split tab-separated line (more reliable for flatpak list output)
/// \param line
/// \param columns
///
void splitTabSeparated(const std::string & line, std::vector<std::string> & columns)
{
    std::stringstream ss(line);
    std::string column;
    
    while (std::getline(ss, column, '\t')) {
        // Trim leading and trailing whitespace
        column.erase(0, column.find_first_not_of(" \t"));
        column.erase(column.find_last_not_of(" \t") + 1);
        columns.push_back(column);
    }
}



///
/// \brief getAppRuntimeEnv
/// \param app
/// \return
///
AppRuntimeEnv getAppRuntimeEnv(const FlatApp & app)
{
    AppRuntimeEnv env;

    std::string output = runCommand("flatpak info " + app.id);
    std::stringstream ss(output);
    std::string line;

    while (std::getline(ss, line))
    {
        auto po = line.find("Runtime:");
        if ( po != std::string::npos)
        {
            // Runtime: org.gnome.Platform/x86_64/49
            std::string value = line.substr(po + std::string("Runtime:").size());

            value.erase(0, value.find_first_not_of(" \t"));
            
            // Extract version (last component after /)
            env.runtimeVersion = value.substr(value.find_last_of('/') + 1);
            
            // Extract only the application ID (first component before first /)
            size_t slashPos = value.find('/');
            if (slashPos != std::string::npos) {
                env.runtimeId = value.substr(0, slashPos);
            } else {
                env.runtimeId = value;
            }
            continue;
        }

        po = line.find("Sdk:");
        if (po != std::string::npos)
        {
            // Sdk: org.gnome.Sdk/x86_64/49
            std::string value = line.substr(po + std::string("Sdk:").size() );
            value.erase(0, value.find_first_not_of(" \t"));
            
            // Extract version (last component after /)
            env.sdkVersion = value.substr(value.find_last_of('/') + 1);
            
            // Extract only the application ID (first component before first /)
            size_t slashPos = value.find('/');
            if (slashPos != std::string::npos) {
                env.sdkId = value.substr(0, slashPos);
            } else {
                env.sdkId = value;
            }
            continue;
        }
        po = line.find("Installed:");
        if (po != std::string::npos)
        {
           // 83.6?MB
           std::string value = line.substr(std::string("Installed:").size());
           value.erase(0, value.find_first_not_of(" \t"));
           // todo more
        }
    }

    return env;
}

///
/// \brief enumApps - enumerate all flatpak applications in two passes
/// Pass 1: Get application IDs, versions, branches, origins using tab-separated columns
/// Pass 2: Get display names and correlate with application IDs
/// \return
///
std::vector<FlatApp> enumApps()
{
    std::vector<FlatApp> apps;
    std::map<std::string, FlatApp> appsById;

    // Pass 1: Get core info (IDs, versions, branches, origins)
    // Using tab separator for reliable parsing (--columns uses tabs with flatpak)
    std::string output = runCommand("flatpak list --app --columns=application,version,branch,origin,installation");
    std::stringstream ss(output);
    std::string line;

    while (std::getline(ss, line))
    {
        if (line.empty()) continue;

        std::vector<std::string> columns;
        splitTabSeparated(line, columns);

        // Expected columns: application(0), version(1), branch(2), origin(3), installation(4)
        if (columns.size() < 3) continue;

        const std::string & appId = columns[0];
        
        // Skip header line and invalid entries
        if (appId == "APPLICATION" || appId.empty()) continue;

        FlatApp app;
        app.id      = appId;
        app.version = columns.size() > 1 ? columns[1] : "";
        app.branch  = columns.size() > 2 ? columns[2] : "";
        app.source  = columns.size() > 3 ? columns[3] : "";
        
        appsById[appId] = app;
    }

    // Pass 2: Get display names and correlate
    output = runCommand("flatpak list --app --columns=name,application");
    ss = std::stringstream(output);

    while (std::getline(ss, line))
    {
        if (line.empty()) continue;

        std::vector<std::string> columns;
        splitTabSeparated(line, columns);

        // Expected columns: name(0), application(1)
        if (columns.size() < 2) continue;

        const std::string & displayName = columns[0];
        const std::string & appId       = columns[1];

        // Skip header line
        if (appId == "APPLICATION" || appId.empty()) continue;

        // Find the app we created in pass 1 and set its display name
        auto it = appsById.find(appId);
        if (it != appsById.end()) {
            it->second.name = displayName;
        }
    }

    // Convert map to vector and filter
    for (auto & pair : appsById)
    {
        FlatApp & app = pair.second;
        
        // Only add valid entries with an application ID
        if (!app.id.empty()) {
            apps.push_back(app);
        }
    }

    return apps;
}

///
/// \brief Enumerate Flatpak Runtimes - two passes for reliable parsing
/// Pass 1: Get runtime IDs, versions, branches, origins (tab-separated)
/// Pass 2: Get display names and correlate with runtime IDs
/// \return
///
std::vector<FlatRuntime> enumRuntimes()
{
    std::vector<FlatRuntime> runtimes;
    std::map<std::string, FlatRuntime> runtimesById;

    // Pass 1: Get core info (IDs, versions, branches, origins)
    std::string output = runCommand("flatpak list --runtime --columns=application,version,branch,origin,installation");
    std::stringstream ss(output);
    std::string line;

    while (std::getline(ss, line))
    {
        if (line.empty()) continue;

        std::vector<std::string> columns;
        splitTabSeparated(line, columns);

        // Expected columns: application(0), version(1), branch(2), origin(3), installation(4)
        if (columns.size() < 3) continue;

        const std::string & runtimeId = columns[0];

        // Skip header line and invalid entries
        if (runtimeId == "APPLICATION" || runtimeId.empty()) continue;

        // Skip entries without a dot (these are not valid runtime IDs)
        if (runtimeId.find('.') == std::string::npos) continue;

        FlatRuntime rt;
        rt.id      = runtimeId;
        rt.version = columns.size() > 1 ? columns[1] : "";
        rt.branch  = columns.size() > 2 ? columns[2] : "";
        rt.source  = columns.size() > 3 ? columns[3] : "";

        runtimesById[runtimeId] = rt;
    }

    // Pass 2: Get display names and correlate
    output = runCommand("flatpak list --runtime --columns=name,application");
    ss = std::stringstream(output);

    while (std::getline(ss, line))
    {
        if (line.empty()) continue;

        std::vector<std::string> columns;
        splitTabSeparated(line, columns);

        // Expected columns: name(0), application(1)
        if (columns.size() < 2) continue;

        const std::string & displayName = columns[0];
        const std::string & runtimeId   = columns[1];

        // Skip header line
        if (runtimeId == "APPLICATION" || runtimeId.empty()) continue;

        // Find the runtime we created in pass 1 and set its display name
        auto it = runtimesById.find(runtimeId);
        if (it != runtimesById.end()) {
            it->second.name = displayName;
        }
    }

    // Convert map to vector
    for (auto & pair : runtimesById)
    {
        FlatRuntime & rt = pair.second;
        
        // Only add valid entries
        if (!rt.id.empty()) {
            runtimes.push_back(rt);
        }
    }

    return runtimes;
}

///
/// \brief findRunTimes
/// \param runtimes
/// \param env
/// \param app
///
void findRunTimes(std::vector<FlatRuntime> & runtimes,
                  const AppRuntimeEnv      & env,
                  FlatApp                  & app)
{
    // search Runtime
    if (!env.runtimeId.empty())
    {
        for (auto & rt : runtimes)
        {
            if (rt.id == env.runtimeId)
            {
                app.runtime = &rt;
                // Ensure version is set from app info if empty
                if (rt.version.empty() && !env.runtimeVersion.empty()) {
                    rt.version = env.runtimeVersion;
                }
                rt.count++;
                break;
            }
        }
    }

    // search SDK
    if (!env.sdkId.empty())
    {
        for (auto & rt : runtimes)
        {
            if (rt.id == env.sdkId)
            {
                app.sdk = &rt;
                // Ensure version is set from app info if empty
                if (rt.version.empty() && !env.sdkVersion.empty()) {
                    rt.version = env.sdkVersion;
                }
                rt.count++;
                break;
            }
        }
    }

    if ( ! app.sdk )
    {
       // printf("No SDK found for app '%s'  sdk %s, rt %s\n",app.name.c_str(),env.sdkId.c_str(),env.runtimeId.c_str() );
    }
}

///
/// \brief enumAppExtensions
/// \param app
///
void enumAppExtensions(FlatApp & app)
{
    std::string output = runCommand("flatpak info --show-extensions " + app.id);

    std::stringstream ss(output);
    std::string line;

    FlatExtension current;
    bool inExtensionBlock = false;

    while (std::getline(ss, line)) {
        std::string trimmed = line;
        trimmed.erase(0, trimmed.find_first_not_of(" \t"));

        // Start eines neuen Extension-Blocks
        if (trimmed.rfind("Extension:", 0) == 0) {
            // Falls vorher ein Block offen war → speichern
            if (inExtensionBlock && !current.id.empty()) {
                current.count++;
                app.extensions.push_back(current);
            }

            inExtensionBlock = true;
            current = FlatExtension(); // reset

            // Full string looks like: "runtime/org.freedesktop.LinuxAudio.Plugins.Calf/x86_64/25.08"
            std::string fullExtId = trimmed.substr(std::string("Extension:").size());
            fullExtId.erase(0, fullExtId.find_first_not_of(" \t"));
            
            // Extract version (last component after last /)
            current.version = fullExtId.substr(fullExtId.find_last_of('/') + 1);
            
            // Extract only the ID part (second component between first and second /)
            // Format: runtime/[ID]/x86_64/version
            size_t firstSlash = fullExtId.find('/');
            size_t secondSlash = fullExtId.find('/', firstSlash + 1);
            
            if (firstSlash != std::string::npos && secondSlash != std::string::npos) {
                current.id = fullExtId.substr(firstSlash + 1, secondSlash - firstSlash - 1);
            } else {
                current.id = fullExtId;  // Fallback if format is unexpected
            }
            
            // Update global max length for consistent column alignment
            g_maxComponentIdLen = std::max(g_maxComponentIdLen, current.id.size());

            continue;
        }

        // Name extrahieren
        if (inExtensionBlock && trimmed.rfind("ID:", 0) == 0) {
            std::string name = trimmed.substr(std::string("ID:").size());
            name.erase(0, name.find_first_not_of(" \t"));
            current.name = name;
            continue;
        }
    }

    // Letzten Block speichern
    if (inExtensionBlock && !current.id.empty()) {
        current.count++;
        app.extensions.push_back(current);
    }
}


///
/// \brief resolveDependencies
/// \param app
/// \param runtimes
///
void resolveDependencies(FlatApp & app,
                         std::vector<FlatRuntime> & runtimes)
{
    // 1. Runtime + SDK aus flatpak info holen
    AppRuntimeEnv env = getAppRuntimeEnv(app);

    // 2. Runtime + SDK Pointer setzen
    findRunTimes(runtimes, env, app);

    // 3. Extensions bestimmen
    enumAppExtensions(app);

    // 4. count für App selbst erhöhen (optional)
    app.count++;
}


///
/// \brief printDependencyTreeVerbos
/// \param app
///
void printDependencyTreeVerbos(const FlatApp & app)
{
    std::cout << "App:\n";
    printField("Name:",    app.name);
    printField("ID:",      app.id);
    printField("Version:", app.version);
    printField("Branch:",  app.branch);
    printField("Source:",  app.source);
    printField("Count:",   std::to_string(app.count));
    std::cout << "\n";

    // Runtime
    if (app.runtime) {
        std::cout << "Runtime:\n";
        printField("Name:",    app.runtime->name);
        printField("ID:",      app.runtime->id);
        printField("Version:", app.runtime->version);
        printField("Branch:",  app.runtime->branch);
        printField("Source:",  app.runtime->source);
        printField("Count:",   std::to_string(app.runtime->count));
        std::cout << "\n";
    }

    // SDK
    if (app.sdk) {
        std::cout << "Sdk:\n";
        printField("Name:",    app.sdk->name);
        printField("ID:",      app.sdk->id);
        printField("Version:", app.sdk->version);
        printField("Branch:",  app.sdk->branch);
        printField("Source:",  app.sdk->source);
        printField("Count:",   std::to_string(app.sdk->count));
        std::cout << "\n";
    }

    // Extensions
    if (!app.extensions.empty()) {
        std::cout << "Extensions:\n";
        for (const auto & ext : app.extensions) {
            printField("Name:",    ext.name);
            printField("ID:",      ext.id);
            printField("Version:", ext.version);
            printField("Branch:",  ext.branch);
            printField("Source:",  ext.source);
            printField("Count:",   std::to_string(ext.count));
            std::cout << "\n";
        }
    }
}

///
/// \brief printDependencyTree
/// \param app
///
void printDependencyTree(const FlatApp & app)
{
    // 1) Leerzeile vor jeder neuen App
    std::cout << "\n";

    // 2) Kopfzeile
    std::cout << app.name << " (" << app.id << ")";
    if (!app.version.empty())
        std::cout << "  " << app.version;
    std::cout << "\n";

    bool hasRuntimeOrSdk = (app.runtime != nullptr || app.sdk != nullptr);
    bool hasExtensions   = !app.extensions.empty();

    // Calculate padding for this app (Runtime + SDK + Extensions)
    size_t maxIdLen = g_maxComponentIdLen;

    // 3) Runtime
    if (app.runtime) {
        std::cout << "├── Runtime: "
                  << pad(app.runtime->id, maxIdLen + 2)
                  << " (" << app.runtime->version << ")\n";
    }

    // 4) SDK
    if (app.sdk) {
        if (app.runtime)
            std::cout << "├── ";
        else
            std::cout << "├── ";
        std::cout << "SDK:     "
                  << pad(app.sdk->id, maxIdLen + 2)
                  << " (" << app.sdk->version << ")\n";
    }

    // 5) Extensions
    if (hasExtensions) {
        if (hasRuntimeOrSdk)
            std::cout << "└── Extensions:\n";
        else
            std::cout << "├── Extensions:\n";

        for (size_t i = 0; i < app.extensions.size(); ++i) {
            const auto & ext = app.extensions[i];
            bool last = (i == app.extensions.size() - 1);

            std::cout << "      "
                      << (last ? "└── " : "├── ")
                      << pad(ext.id, maxIdLen + 2)
                      << " (" << ext.version << ")\n";
        }
    }
}

///
/// \brief runtimeComment
/// \param rt
/// \param all
/// \return
///
std::string runtimeComment(const FlatRuntime & rt,
                           const std::vector<FlatRuntime> & all)
{
    const std::string & id = rt.id;

    // NVIDIA runtimes
    if (id.find("nvidia") != std::string::npos) {
        if (rt.count > 0)
            return "in use (GPU)";
        return "removable (old NVIDIA version)";
    }

    // GL.default
    if (id.find("GL.default") != std::string::npos) {
        std::string newest;
        for (const auto & r : all) {
            if (r.id.find("GL.default") != std::string::npos) {
                if (r.version > newest)
                    newest = r.version;
            }
        }
        if (rt.version == newest)
            return "required (OpenGL fallback)";
        return "optional (old GL.default)";
    }

    // GL32.default
    if (id.find("GL32.default") != std::string::npos) {
        std::string newest;
        for (const auto & r : all) {
            if (r.id.find("GL32.default") != std::string::npos) {
                if (r.version > newest)
                    newest = r.version;
            }
        }
        if (rt.version == newest)
            return "required (32-bit OpenGL fallback)";
        return "optional (old GL32.default)";
    }

    // openh264
    if (id.find("openh264") != std::string::npos) {
        std::string newest;
        for (const auto & r : all) {
            if (r.id.find("openh264") != std::string::npos) {
                if (r.version > newest)
                    newest = r.version;
            }
        }
        if (rt.version == newest)
            return "required (H.264 codec)";
        return "optional (old openh264)";
    }

    // Wine Gecko / Mono
    if (id.find("Wine.gecko") != std::string::npos)
        return "required for Wine (HTML engine)";
    if (id.find("Wine.mono") != std::string::npos)
        return "required for Wine (.NET runtime)";

    // LinuxAudio plugins
    if (id.find("LinuxAudio.Plugins") != std::string::npos)
        return "optional (audio plugins)";

    // freedesktop.Platform SDK
    if (id.find("org.freedesktop.Platform") != std::string::npos) {
        if (rt.count == 0)
            return "removable (unused)";
        return "required (SDK/runtime)";
    }

    return "unknown";
}

///
/// \brief buildRuntimeJson
/// \param runtimes
/// \return
///
json buildRuntimeJson(const std::vector<FlatRuntime> & runtimes)
{
    json root;
    root["runtimes"] = json::array();

    for (const auto & rt : runtimes) {

        json entry;
        entry["id"]      = rt.id;
        entry["version"] = rt.version;
        entry["count"]   = rt.count;
        entry["comment"] = runtimeComment(rt, runtimes);

        root["runtimes"].push_back(entry);
    }

    return root;
}


///
/// \brief printRuntimeUsage
/// \param runtimes
///
void printRuntimeUsage(const std::vector<FlatRuntime> & runtimes)
{
    if (g_jsonOutput) {
        json j = buildRuntimeJson(runtimes);
        std::cout << j.dump(4) << "\n";   // pretty print
        return;
    }
    std::cout << "\nRuntimes (sorted by usage):\n\n";

    // Sort by count (descending)
    std::vector<FlatRuntime> sorted = runtimes;
    std::sort(sorted.begin(), sorted.end(),
              [](const FlatRuntime & a, const FlatRuntime & b) {
                  return a.count > b.count;
              });

    // Determine dynamic column widths
    size_t maxIdLen = 10;       // minimum width
    size_t maxVersionLen = 8;   // minimum width

    for (const auto & rt : sorted) {
        maxIdLen = std::max(maxIdLen, rt.id.size());
        maxVersionLen = std::max(maxVersionLen, rt.version.size());
    }

    // Header
    std::cout << pad("Count", 6)
              << pad("Runtime ID", maxIdLen + 2)
              << pad("Version", maxVersionLen + 2)
              << "Comment\n";

    std::cout << std::string(6 + maxIdLen + 2 + maxVersionLen + 2 + 30, '-') << "\n";

    // Rows
    for (const auto & rt : sorted) {

        std::string comment = runtimeComment(rt, runtimes);
        std::string color   = colorForComment(comment);
        std::string reset   = resetIfColor();

        std::cout << pad(std::to_string(rt.count), 6)
                  << pad(rt.id, maxIdLen + 2)
                  << pad(rt.version, maxVersionLen + 2)
                  << color << comment << reset
                  << "\n";
    }

    std::cout << "\n";
}


///
/// \brief printUnusedRuntimes - Compact view of all unused runtimes (organized by type)
/// \param runtimes
///
void printUnusedRuntimes(const std::vector<FlatRuntime> & runtimes)
{
    std::vector<const FlatRuntime*> unused;
    
    for (const auto & rt : runtimes) {
        if (rt.count == 0) {
            unused.push_back(&rt);
        }
    }

    if (unused.empty()) {
        return;
    }

    std::cout << "\nUnused Runtimes that could be removed:\n\n";

    // Group by prefix for better readability
    std::map<std::string, std::vector<const FlatRuntime*>> grouped;
    
    for (const auto & rt : unused) {
        std::string prefix;
        
        // Extract meaningful prefix
        if (rt->id.find("nvidia") != std::string::npos) {
            prefix = "NVIDIA (GPU)";
        } else if (rt->id.find("GL.") != std::string::npos) {
            prefix = "OpenGL";
        } else if (rt->id.find("LinuxAudio") != std::string::npos) {
            prefix = "Audio Plugins";
        } else if (rt->id.find("Platform") != std::string::npos) {
            prefix = "Platform/Extensions";
        } else if (rt->id.find("freedesktop") != std::string::npos) {
            prefix = "Freedesktop";
        } else {
            prefix = "Other";
        }
        
        grouped[prefix].push_back(rt);
    }

    // Print grouped view
    for (const auto & pair : grouped) {
        const auto & prefix = pair.first;
        const auto & group = pair.second;

        std::cout << prefix << " (" << group.size() << " unused):\n";
        
        for (const auto & rt : group) {
            std::string verStr = rt->version.empty() ? "(no version)" : rt->version;
            std::cout << "  • " << rt->id << " " << verStr << "\n";
        }
        std::cout << "\n";
    }

    std::cout << "Total unused: " << unused.size() << " runtimes\n\n";
}

///
/// \brief printRuntimesWithApps - Show all runtimes with the apps that use them
/// \param runtimes
/// \param apps
///
void printRuntimesWithApps(const std::vector<FlatRuntime> & runtimes,
                           const std::vector<FlatApp> & apps)
{
    std::cout << "\nRuntimes with Apps that use them:\n\n";

    // Iterate through all runtimes
    for (const auto & rt : runtimes) {
        // Skip runtimes that are not used
        if (rt.count == 0) continue;

        // Print runtime header
        std::cout << rt.id << " (" << rt.version << ")\n";

        // Find all apps that use this runtime
        bool hasApps = false;
        for (const auto & app : apps) {
            if (app.runtime && app.runtime->id == rt.id) {
                std::cout << "  ├── " << app.name
                          << " (" << app.id << ")  " << app.version << "\n";
                hasApps = true;
            }
        }

        // Find all apps that use this SDK
        for (const auto & app : apps) {
            if (app.sdk && app.sdk->id == rt.id) {
                std::cout << "  ├── " << app.name
                          << " (" << app.id << ")  " << app.version << " [SDK]\n";
                hasApps = true;
            }
        }

        if (hasApps) {
            std::cout << "\n";
        }
    }
}

///
/// \brief printNvidiaRuntimeUsage
/// \param runtimes
///
void printNvidiaRuntimeUsage(const std::vector<FlatRuntime> & runtimes)
{

    std::cout << "\nNvidia Runtimes (sorted by usage):\n\n";

    // Sort by count (descending)
    std::vector<FlatRuntime> sorted = runtimes;
    std::sort(sorted.begin(), sorted.end(),
              [](const FlatRuntime & a, const FlatRuntime & b) {
                  return a.count > b.count;
              });

    // Determine dynamic column widths
    size_t maxIdLen = 10;       // minimum width
    size_t maxVersionLen = 8;   // minimum width

    for (const auto & rt : sorted) {
        maxIdLen = std::max(maxIdLen, rt.id.size());
        maxVersionLen = std::max(maxVersionLen, rt.version.size());
    }

    // Header
    std::cout << pad("Count", 6)
              << pad("Runtime ID", maxIdLen + 2)
              << pad("Version", maxVersionLen + 2)
              << "Comment\n";

    std::cout << std::string(6 + maxIdLen + 2 + maxVersionLen + 2 + 30, '-') << "\n";

    // Rows
    for (const auto & rt : sorted)
    {
        if (rt.id.find("nvidia") != std::string::npos)
        {
            std::string comment = runtimeComment(rt, runtimes);
            std::string color   = colorForComment(comment);
            std::string reset   = resetIfColor();

            std::cout << pad(std::to_string(rt.count), 6)
                      << pad(rt.id, maxIdLen + 2)
                      << pad(rt.version, maxVersionLen + 2)
                      << color << comment << reset
                      << "\n";
            }
    }

    std::cout << "\n";
}

///
/// \brief buildAppJson
/// \param apps
/// \return
///
json buildAppJson(const std::vector<FlatApp> & apps)
{
    json root;
    root["apps"] = json::array();

    for (const auto & app : apps) {

        json entry;

        // Base info from FlatInfo
        entry["name"]    = app.name;
        entry["id"]      = app.id;
        entry["version"] = app.version;

        // Runtime
        if (app.runtime)
            entry["runtime"] = app.runtime->id + "//" + app.runtime->version;
        else
            entry["runtime"] = nullptr;

        // SDK
        if (app.sdk)
            entry["sdk"] = app.sdk->id + "//" + app.sdk->version;
        else
            entry["sdk"] = nullptr;

        // Extensions
        entry["extensions"] = json::array();
        for (const auto & ext : app.extensions) {
            entry["extensions"].push_back(ext.id + "//" + ext.version);
        }

        root["apps"].push_back(entry);
    }

    return root;
}


///
/// \brief Check for current used NVIDIA runtime in operating system
///        and update usage count for the same version found in runtimes
/// \param runtimes
///
void updateNvidiaRuntimeUsage(std::vector<FlatRuntime> & runtimes)
{
    // NVIDIA-Version auslesen
    std::string nvOutput = runCommand("cat /proc/driver/nvidia/version");

    // Beispiele:
    // NVRM version: NVIDIA UNIX x86_64 Kernel Module  595.71.05  Fri Apr 24 ...
    // NVRM version: NVIDIA UNIX x86_64 Kernel Module  595.84  Wed Jun 10 ...
    // Match either Major.Minor.Patch or Major.Minor format
    std::regex re("(\\d+)\\.(\\d+)(?:\\.(\\d+))?");
    std::smatch match;

    if (!std::regex_search(nvOutput, match, re)) {
        std::cout << "No NVIDIA-Version found.\n";
        return;
    }

    std::string major = match[1];
    std::string minor = match[2];
    std::string patch = match[3].str();  // Empty string if no patch found

    // Flatpak-Runtime-Format
    // If patch exists: nvidia-595-84-05, otherwise: nvidia-595-84
    std::string flatpakNvId = "nvidia-" + major + "-" + minor;
    if (!patch.empty()) {
        flatpakNvId += "-" + patch;
    }

    std::cout << "\nCurrent used NVIDIA-Version: " << flatpakNvId << "\n";

    // passende Runtime finden
    bool found = false;

    for (auto & rt : runtimes) {
        if (rt.id.find(flatpakNvId) != std::string::npos) {
            rt.count++;
            found = true;
            std::cout << "mark used : " << rt.id << "\n";
        }
    }

    if (!found) {
        std::cout << "No matched NVIDIA-Runtime installed.\n";
    }
}

///
/// \brief removeUnusedNvidiaRuntimes
/// \param runtimes
/// \param remove
///
void removeUnusedNvidiaRuntimes(std::vector<FlatRuntime> & runtimes,
                                bool remove = true)
{
    std::vector<std::string> toRemove;

    // 1. Unbenutzte NVIDIA-Runtimes finden
    for (const auto & rt : runtimes) {
        if (rt.id.find("nvidia") != std::string::npos &&
            rt.count == 0)
        {
            toRemove.push_back(rt.id);
        }
    }

    if (toRemove.empty()) {
        std::cout << "No unused NVIDIA-Runtimes found.\n";
        return;
    }

    std::cout << "\nUnused NVIDIA-Runtimes:\n";
    for (const auto & id : toRemove) {
        std::cout << "  " << id << "\n";
    }

    // 2. Optional wirklich entfernen
    if (remove) {
        std::cout << "\nRemove unused NVIDIA-Runtimes…\n";

        for (const auto & id : toRemove) {
            std::string cmd = "flatpak uninstall -y " + id;
            std::cout << "  " << cmd << "\n";
            runCommand(cmd);
        }

        // 3. Aus dem Vector entfernen
        runtimes.erase(
            std::remove_if(runtimes.begin(), runtimes.end(),
                           [&](const FlatRuntime & rt) {
                               return std::find(toRemove.begin(),
                                                toRemove.end(),
                                                rt.id) != toRemove.end();
                           }),
            runtimes.end()
            );

        std::cout << "\nReady.\n";
    }
}


int main(int argc, char * argv[])
{
    Config cfg = parseCommandLine(argc, argv);

    g_noColor = cfg.noColor;

    std::vector<FlatApp>     apps     = enumApps();
    std::vector<FlatRuntime> runtimes = enumRuntimes();


    for (auto & app : apps)
    {
        AppRuntimeEnv env = getAppRuntimeEnv(app);
        findRunTimes(runtimes, env, app);
        enumAppExtensions(app);
    }

    for (auto & app : apps)
    {
        resolveDependencies(app, runtimes);
    }

    // Calculate max component ID length for consistent column alignment
    g_maxComponentIdLen = 10;  // Minimum width
    for (const auto & app : apps) {
        if (app.runtime)
            g_maxComponentIdLen = std::max(g_maxComponentIdLen, app.runtime->id.size());
        if (app.sdk)
            g_maxComponentIdLen = std::max(g_maxComponentIdLen, app.sdk->id.size());
        for (const auto & ext : app.extensions)
            g_maxComponentIdLen = std::max(g_maxComponentIdLen, ext.id.size());
    }

    for (const auto & app : apps)
    {
        printDependencyTree(app);
    }

    // Print summary of unused runtimes
    printUnusedRuntimes(runtimes);

    // Print runtimes with their apps
    printRuntimesWithApps(runtimes, apps);

    // Update NVIDIA-Runtime usage (not referenced from any app ...)
    updateNvidiaRuntimeUsage(runtimes);

    if (cfg.jsonRuntimes)
    {
        std::cout << buildRuntimeJson(runtimes).dump(4) << "\n";
    }
    else
    {
        printRuntimeUsage(runtimes);
    }

    if (cfg.jsonApps)
    {
        std::cout << buildAppJson(apps).dump(4) << "\n";
    }
    else
    {
     //   printAppList(apps);
    }

    printNvidiaRuntimeUsage(runtimes);

    if (cfg.removeUnusedNvidia)
    {
        removeUnusedNvidiaRuntimes(runtimes, true);
    }

    return 0;
}

