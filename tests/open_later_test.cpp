// The editor's loads decode off the message thread (NordVstProcessor::openLater).
//
// A piano is the heaviest load there is: a cold loadPiano holds its caller for the whole open of
// a ~200 MB file. Through openLater the message thread runs its loop meanwhile, and the longest
// it is held at once must be a small part of that cold open. Known-bad, a load that decodes again
// instead of taking what the worker decoded holds it for the whole open. Going back to the piano
// the last load replaced is a swap: known-bad, a decode again, about the cold open.
//
// The browser's groups come from the head of every sample and piano file (816 samples in the
// library): the editor reads them on a worker too, and opening the browser must not wait for
// them. Known-bad, a browser that reads the heads when it opens holds the message thread for
// the whole read.
//
// Needs content/piano, three pianos at least, and content/samples; exits 2 without them, like
// panel_audio.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

double msSince(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

// Runs the message loop in 5 ms slices until `until` is true (or 60 s): the longest slice's
// overrun past its 5 ms, which is how long one message held the thread.
template <class Until>
double longestHold(Until until) {
    double longest = 0.0;
    const auto start = std::chrono::steady_clock::now();
    while (!until() && msSince(start) < 60000.0) {
        const auto t = std::chrono::steady_clock::now();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        longest = std::max(longest, msSince(t) - 5.0);
    }
    return longest;
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    auto pianos = NordVstProcessor::availablePianos();
    if (pianos.size() < 3) {
        std::cerr << "  content/piano holds fewer than three pianos: this test opens three\n";
        return 2;
    }
    // the two largest, the loads the worker is for
    std::sort(pianos.begin(), pianos.end(), [](const juce::File& a, const juce::File& b) { return a.getSize() > b.getSize(); });
    const auto& first = pianos.getReference(0);
    const auto& second = pianos.getReference(1);
    const auto& smallest = pianos.getReference(pianos.size() - 1);
    auto owner = std::make_unique<NordVstProcessor>();
    NordVstProcessor& p = *owner;

    const auto t = std::chrono::steady_clock::now();
    check(p.loadPiano(first), "the cold load opens " + first.getFileName().toStdString());
    const double cold = msSince(t);

    int calls = 0;
    bool opened = false;
    p.openLater(second, [&](bool ok) {
        ++calls;
        opened = ok;
    });
    check(p.opening(), "an open not yet applied is pending");
    const double held = longestHold([&] { return calls > 0; });
    std::cout << "  cold loadPiano " << cold << " ms; through openLater the message thread was held at most " << held
              << " ms at once\n";
    check(calls == 1 && opened, "openLater reports its open once, opened");
    check(p.pianoName() == second.getFileNameWithoutExtension(), "and the piano it opened is the one loaded");
    check(!p.opening(), "and nothing is pending after it");
    check(held < cold / 4.0, "the message thread is held for a small part of the cold open");

    // The newest wins: two opens in a row, and only the second applies.
    int firstCalls = 0, secondCalls = 0;
    p.openLater(first, [&](bool) { ++firstCalls; });
    p.openLater(smallest, [&](bool) { ++secondCalls; });
    longestHold([&] { return secondCalls > 0; });
    check(firstCalls == 0 && secondCalls == 1, "an open overtaken by a newer one never reports");
    check(p.pianoName() == smallest.getFileNameWithoutExtension(), "and the newer one is the piano loaded");

    // Back to the piano the last load replaced: a swap, not a decode. Known-bad, a load that
    // decodes it again takes about the cold open.
    const auto back = std::chrono::steady_clock::now();
    check(p.loadPiano(second), "going back opens " + second.getFileName().toStdString());
    const double swapped = msSince(back);
    std::cout << "  back to the piano just replaced: " << swapped << " ms\n";
    check(swapped < cold / 10.0, "going back to the piano just replaced is a swap");

    // The browser opens at once over the samples, and its groups follow.
    const auto samples = NordVstProcessor::availableSamples();
    if (samples.isEmpty()) {
        std::cerr << "  content/samples holds no sample: this test browses them\n";
        return 2;
    }
    {
        NordVstEditor editor(p);
        // the walk is the samples: SYNTH A's row of the MENU, in SAMPLES, chosen then listed
        p.state().getParameter("synth.a.mode")->setValueNotifyingHost(0.0f);
        for (int press = 0; press < 2; ++press) {
            const auto at = editor.menuParts().places[std::size_t(nordvst::places::index(false, 0))].row.getCentre();
            const auto now = juce::Time::getCurrentTime();
            editor.mouseDown({juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(),
                              juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                              juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                              juce::MouseInputSource::defaultTiltY, &editor, &editor, now, at, now, 1, false});
        }
        const nordvst::ProgramBrowser* browser = nullptr;
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<const nordvst::ProgramBrowser*>(c)) browser = b;
        if (browser == nullptr) {
            std::cerr << "  FAIL  the editor has no browser\n";
            return 1;
        }
        auto t0 = std::chrono::steady_clock::now();
        editor.openBrowser();
        const double shown = msSince(t0);
        // no message has run since the editor was made, so the heads' groups cannot be in yet
        check(editor.readingHeads() && browser->groupCount() == 1,
              "the browser opens on one group while the heads are read, not after reading them");
        const double later = longestHold([&] { return !editor.readingHeads(); });
        const double browserHeld = std::max(shown, later);
        // what reading every head takes, warm now: what a browser reading them at open would hold
        t0 = std::chrono::steady_clock::now();
        for (const auto& f : samples) {
            char bytes[4096];
            juce::FileInputStream in(f);
            if (in.openedOk()) in.read(bytes, sizeof bytes);
        }
        const double read = msSince(t0);
        std::cout << "  " << samples.size() << " sample heads read in " << read << " ms; the browser held the message"
                  << " thread at most " << browserHeld << " ms at once\n";
        check(!editor.readingHeads(), "the heads are read");
        check(browserHeld < read, "the browser holds the message thread for less than the read");
        check(browser->isVisible(), "the browser is open");
        check(browser->groupCount() > 1, "and shows the samples' categories once read");
    }

    owner.reset();   // the worker joined before the processor goes
    std::cout << (failures == 0 ? "open_later: ok\n" : "open_later: FAILED\n");
    return failures == 0 ? 0 : 1;
}
