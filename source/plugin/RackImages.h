#pragma once

#include <juce_graphics/juce_graphics.h>

#include <map>
#include <string>

namespace nordvst {

/** The rack's images as decoded, one set a process. Each instance holds it
    (juce::SharedResourcePointer), so a window opened again finds them: JUCE's own cache
    drops an image a few seconds after the last window closes. Empty until a window has
    opened. Message thread. */
class RackImages {
public:
    /** The image of `file`, through `read` the first time; one that is not there is looked
        for again at each call. */
    juce::Image get(const char* file, juce::Image (*read)(const char*)) {
        auto& image = images_[file];
        if (!image.isValid()) image = read(file);
        return image;
    }
    [[nodiscard]] bool empty() const { return images_.empty(); }

private:
    std::map<std::string, juce::Image> images_;
};

}  // namespace nordvst
