// Run once per profile. The same backup covers the editor and game across launcher updates.
// Included after the launcher file helpers in main.cpp.
#pragma once

// Only migrate builds where gem_audio supports the extended buffer list.
static bool SupportsExtendedAudio(const std::wstring& exe, const std::vector<std::wstring>& dlls)
{
    if (std::none_of(dlls.begin(), dlls.end(), [](const std::wstring& path) {
        return !_wcsicmp(PathFindFileNameW(path.c_str()), L"gem_audio.dll");
    })) return false;
    std::ifstream file(std::filesystem::path(exe), std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!file.read((char*)&dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return false;
    file.seekg(dos.e_lfanew);
    if (!file.read((char*)&nt, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE) return false;
    auto name = PathFindFileNameW(exe.c_str());
    auto stamp = nt.FileHeader.TimeDateStamp, size = nt.OptionalHeader.SizeOfImage;
    return (!_wcsicmp(name, L"call_to_arms.exe") && stamp == 0x6afc6d57 && size == 0x1737000)
        || (!_wcsicmp(name, L"call_to_arms_ed.exe") && stamp == 0x6afc6e14 && size == 0x1557000);
}

// Find only options > sound > buffers. Ignore comments, quoted braces and other buffers keys.
// Return an empty string for malformed or ambiguous profiles.
static std::string WithDefaultAudioBuffers(const std::string& text, bool had128Default = false)
{
    const auto missing = std::string::npos;
    size_t i = text.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;
    size_t root = missing, sound = missing, buffers = missing, end = missing;
    int depth = 0;
    bool inSound = false, preserve = false;
    auto skip = [&]() {
        while (i < text.size()) {
            if (text[i] == ';') {
                i = text.find_first_of("\r\n", i);
                if (i == missing) i = text.size();
            } else if (std::isspace((unsigned char)text[i])) ++i;
            else break;
        }
    };
    auto token = [&]() -> std::string {
        skip();
        const size_t start = i;
        if (i < text.size() && text[i] == '"') {
            ++i;
            while (i < text.size()) {
                if (text[i++] == '"') return text.substr(start, i - start);
                if (text[i-1] == '\\' && i < text.size()) ++i;
            }
            return {};
        }
        while (i < text.size() && !std::isspace((unsigned char)text[i])
               && text[i] != '{' && text[i] != '}' && text[i] != ';') ++i;
        return text.substr(start, i - start);
    };
    for (;;) {
        skip();
        if (i == text.size()) break;
        if (text[i] == '{') {
            ++i;
            const auto key = token();
            if (key.empty()) return {};
            if (++depth == 1) {
                if (root != missing || key != "options") return {};
                root = i;
            } else if (depth == 2 && key == "sound") {
                if (sound != missing) return {};
                sound = i;
                inSound = true;
            } else if (depth == 3 && inSound && key == "buffers") {
                if (buffers != missing) return {};
                skip();
                buffers = i;
                auto value = token();
                end = i;
                if (value.size() >= 2 && value.front() == '"') value = value.substr(1, value.size()-2);
                if (value != "16" && value != "32" && value != "64" && value != "96" && value != "128") return {};
                // Keep lower choices made after the previous 128-buffer test build.
                preserve = had128Default && value != "128";
                skip();
                if (i == text.size() || text[i] != '}') return {};
            }
        } else if (text[i] == '}') {
            if (depth == 2) inSound = false;
            if (--depth < 0) return {};
            ++i;
        } else if (!depth || token().empty()) return {};
    }
    if (depth || root == missing) return {};
    if (preserve) return text;
    const std::string setting = "\"96\"";
    std::string out = text;
    if (buffers != missing) return out.replace(buffers, end - buffers, setting);
    const std::string nl = text.find("\r\n") == missing ? "\n" : "\r\n";
    if (sound != missing) return out.insert(sound, nl + "\t\t{buffers " + setting + "}");
    return out.insert(root, nl + "\t{sound {buffers " + setting + "}}");
}

static void EnsureDefaultAudioBuffers(const std::wstring& opt)
{
    if (opt.empty()) return; // The first unmodded start creates the profile.
    const auto backup = opt + L".launcher-audio96-backup";
    if (PathFileExistsW(backup.c_str())) return;
    const auto before = ReadFileA(opt);
    const bool had128Default = PathFileExistsW((opt + L".launcher-audio128-backup").c_str());
    const auto after = WithDefaultAudioBuffers(before, had128Default);
    if (after.empty() || !CopyFileW(opt.c_str(), backup.c_str(), TRUE)) {
        Log(L"audio: unexpected layout or backup unavailable, leaving %ls unchanged", opt.c_str());
        return;
    }
    // The backup marks this profile even if its current setting already matches.
    if (before != after && (ReadFileA(opt) != before || !WriteFileAtomic(opt, after))) {
        DeleteFileW(backup.c_str()); // Only the copy created above. Retry next time.
        Log(L"audio: skipped 96, profile changed or could not be written");
        return;
    }
    Log(before == after ? L"audio: kept existing setting, profile backup %ls"
                        : L"audio: set initial buffers to 96, profile backup %ls", backup.c_str());
}
