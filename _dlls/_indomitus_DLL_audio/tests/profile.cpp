// Use the launcher's actual file helpers, selector guard and parser on a scratch profile.
#include "../../../launcher/main.cpp"
#include <cassert>

int wmain(int argc, wchar_t **argv)
{
    assert(argc == 2);
    const std::wstring dir = argv[1];
    const std::vector<std::wstring> dlls{L"other.dll", L"test\\gem_audio.dll"};
    assert(SupportsAudio128(dir + L"\\call_to_arms.exe", dlls));
    assert(SupportsAudio128(dir + L"\\call_to_arms_ed.exe", dlls));
    assert(!SupportsAudio128(dir + L"\\call_to_arms_server.exe", dlls));
    assert(!SupportsAudio128(dir + L"\\call_to_arms.exe", {L"other.dll"}));
    assert(!SupportsAudio128(L"missing.exe", dlls));
    for (auto v : {"16", "32", "64", "96", "128"}) {
        const std::string prefix = "\xef\xbb\xbf{options\r\n;{sound {buffers \"32\"}}\r\n"
            "{video {buffers \"64\"}} {name \"{buffers 32}\"}\r\n{sound {buffers\t\"";
        const std::string suffix = "\"} {volume {master 42}}}\r\n{mods \"invictus:0\"}}\r\n";
        assert(WithAudio128(prefix + v + suffix) == prefix + "128" + suffix);
    }
    assert(WithAudio128("{options}") == "{options\n\t{sound {buffers \"128\"}}}");
    assert(WithAudio128("{options {sound}}") == "{options {sound\n\t\t{buffers \"128\"}}}");
    assert(WithAudio128("{options {sound {buffers 16}}}") == "{options {sound {buffers \"128\"}}}");
    for (auto s : {"", "{options", "{options {sound {buffers 64}}", "{options {sound {buffers \"\"}}}",
                   "{options {sound {buffers 64 32}}}", "{options {sound {buffers 64}{buffers 32}}}",
                   "{options {sound}{sound}}", "{options {sound {buffers unknown}}}", "{keys {sound}}"})
        assert(WithAudio128(s).empty());

    const auto scratch = std::filesystem::path(L"dist") / (L"audio-profile-" + std::to_wstring(GetCurrentProcessId()));
    assert(std::filesystem::create_directory(scratch));
    for (auto v : {L"16", L"32", L"64", L"96", L"128"}) {
        const auto path = (scratch / v).wstring();
        const auto backup = path + L".launcher-audio128-backup";
        const auto initial = "{options {sound {buffers \"" + Utf8(v) + "\"}}}";
        assert(WriteFileAtomic(path, initial));
        EnsureAudio128(path);
        assert(ReadFileA(path) == "{options {sound {buffers \"128\"}}}");
        assert(ReadFileA(backup) == initial);
        for (auto choice : {"16", "32", "64", "96"}) {
            const auto lower = std::string("{options {sound {buffers \"") + choice + "\"}}}";
            assert(WriteFileAtomic(path, lower));
            EnsureAudio128(path);
            assert(ReadFileA(path) == lower && ReadFileA(backup) == initial);
        }
        std::filesystem::remove(path);
        std::filesystem::remove(backup);
    }
    std::filesystem::remove(scratch);
    puts("First launch 128, backups, subsequent lower settings, profile layout and target checks passed");
    return 0;
}
