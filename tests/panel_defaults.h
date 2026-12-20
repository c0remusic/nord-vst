#pragma once
// Every parameter on its default, where a test's hashes and bounds were measured: a level at its middle,
// a toggle off. A fresh instance opens elsewhere, on SOUND INIT's settings (PluginProcessor's constructor).

#include "../source/plugin/PluginProcessor.h"

inline void panelDefaults(juce::AudioProcessor& p) {
    for (auto* param : p.getParameters()) param->setValueNotifyingHost(param->getDefaultValue());
}
