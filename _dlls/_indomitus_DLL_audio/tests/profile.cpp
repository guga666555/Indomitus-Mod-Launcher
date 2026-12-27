// Use the launcher's actual file helpers, selector guard and parser on a scratch profile.
#include "../../../launcher/main.cpp"
#include <cassert>

int wmain(int argc, wchar_t **argv)
{
    assert(argc == 2);
    const std::wstring dir = argv[1];
    const std::vector<std::wstring> dlls{L"other.dll", L"test\\gem_audio.dll"};
    assert(SupportsExtendedAudio(dir + L"\\call_to_arms.exe", dlls));
    assert(SupportsExtendedAudio(dir + L"\\call_to_arms_ed.exe", dlls));
    assert(!SupportsExtendedAudio(dir + L"\\call_to_arms_server.exe", dlls));
    assert(!SupportsExtendedAudio(dir + L"\\call_to_arms.exe", {L"other.dll"}));
    assert(!SupportsExtendedAudio(L"missing.exe", dlls));
    for (auto v : {"16", "32", "64", "96", "128"}) {
        const std::string prefix = "\xef\xbb\xbf{options\r\n;{sound {buffers \"32\"}}\r\n"
            "{video {buffers \"64\"}} {name \"{buffers 32}\"}\r\n{sound {buffers\t\"";
        const std::string suffix = "\"} {volume {master 42}}}\r\n{mods \"invictus:0\"}}\r\n";
        assert(WithDefaultAudioBuffers(prefix + v + suffix) == prefix + "96" + suffix);
    }
    assert(WithDefaultAudioBuffers("{options}") == "{options\n\t{sound {buffers \"96\"}}}");
    assert(WithDefaultAudioBuffers("{options {sound}}") == "{options {sound\n\t\t{buffers \"96\"}}}");
    assert(WithDefaultAudioBuffers("{options {sound {buffers 16}}}") == "{options {sound {buffers \"96\"}}}");
    for (auto s : {"", "{options", "{options {sound {buffers 64}}", "{options {sound {buffers \"\"}}}",
                   "{options {sound {buffers 64 32}}}", "{options {sound {buffers 64}{buffers 32}}}",
                   "{options {sound}{sound}}", "{options {sound {buffers unknown}}}", "{keys {sound}}"})
        assert(WithDefaultAudioBuffers(s).empty() && WithDefaultAudioBuffers(s, true).empty());

    const auto scratch = std::filesystem::path(L"dist") / (L"audio-profile-" + std::to_wstring(GetCurrentProcessId()));
    assert(std::filesystem::create_directory(scratch));
    for (auto v : {L"16", L"32", L"64", L"96", L"128"}) {
        const auto path = (scratch / v).wstring();
        const auto backup = path + L".launcher-audio96-backup";
        const auto initial = "{options {sound {buffers \"" + Utf8(v) + "\"}}}";
        assert(WriteFileAtomic(path, initial));
        EnsureDefaultAudioBuffers(path);
        assert(ReadFileA(path) == "{options {sound {buffers \"96\"}}}");
        assert(ReadFileA(backup) == initial);
        for (auto choice : {"16", "32", "64", "96", "128"}) {
            const auto selected = std::string("{options {sound {buffers \"") + choice + "\"}}}";
            assert(WriteFileAtomic(path, selected));
            EnsureDefaultAudioBuffers(path);
            assert(ReadFileA(path) == selected && ReadFileA(backup) == initial);
        }
        std::filesystem::remove(backup);

        const auto legacy = path + L".launcher-audio128-backup";
        assert(WriteFileAtomic(legacy, "{options}"));
        assert(WriteFileAtomic(path, initial));
        EnsureDefaultAudioBuffers(path);
        const auto expected = Utf8(v) == "128" ? "{options {sound {buffers \"96\"}}}" : initial;
        assert(ReadFileA(path) == expected && ReadFileA(backup) == initial);
        assert(ReadFileA(legacy) == "{options}");
        assert(WriteFileAtomic(path, "{options {sound {buffers \"128\"}}}"));
        EnsureDefaultAudioBuffers(path);
        assert(ReadFileA(path) == "{options {sound {buffers \"128\"}}}");
        std::filesystem::remove(legacy);
        std::filesystem::remove(path);
        std::filesystem::remove(backup);
    }
    std::filesystem::remove(scratch);
    puts("First launch 96, backups, legacy profiles, saved choices, profile layout and target checks passed");
    return 0;
}
