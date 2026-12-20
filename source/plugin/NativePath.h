#pragma once
// juce::File <-> std::filesystem::path without loss: UTF-16 on Windows, UTF-8 elsewhere (a wchar_t
// there is UTF-32, which the library's conversions do not promise to read).

#include <juce_core/juce_core.h>

#include <filesystem>
#include <string>

namespace nordvst {

inline std::filesystem::path nativePath(const juce::File& f) {
#if JUCE_WINDOWS
    return f.getFullPathName().toWideCharPointer();
#else
    return std::filesystem::path(f.getFullPathName().toStdString());
#endif
}

inline juce::File fileOf(const std::filesystem::path& p) {
#if JUCE_WINDOWS
    return juce::File(p.wstring().c_str());
#else
    return juce::File(juce::String::fromUTF8(p.string().c_str()));
#endif
}

}  // namespace nordvst
