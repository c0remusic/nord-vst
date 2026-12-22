// A program is a file, and it comes back the way it went in.
//
// Ticket 14 ruled that a program is a file this plugin owns rather than a bank
// slot, and that STORE exists for the thing a host cannot do — recalling a
// program in a *different* project. That claim is only worth anything if the
// round trip is exact, so this is the round trip: set the panel, store, move
// everything, load, and check every parameter came back.
//
// **The test writes, so it writes to a temporary directory of its own** and
// deletes it afterwards. It never touches the store beside the content.
//
// No audio and no content library: the parameter tree exists whether or not a
// sample was found, and this is about the tree.

#include "../source/plugin/PluginProcessor.h"
#include "temp_folder.h"

#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

std::vector<float> snapshot(const NordVstProcessor& processor) {
    std::vector<float> values;
    for (auto* param : processor.getParameters())
        values.push_back(param->getValue());
    return values;
}

using nordvst::panel::MorphSource;

// Every Morph there is that is not 0: its control and source, to its depth.
std::map<std::string, float> morphs(const NordVstProcessor& processor) {
    std::map<std::string, float> depths;
    for (auto* param : processor.getParameters())
        if (const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            for (int s = 0; s < nordvst::panel::kMorphSourceCount; ++s)
                if (const float d = processor.morphDepth(MorphSource(s), withId->paramID); d != 0.0f)
                    depths[withId->paramID.toStdString() + " " + std::to_string(s)] = d;
    return depths;
}

}  // namespace

int main() {
    const TempFolder temp("nordvst_program_store_test");
    const juce::File dir(temp.path.wstring().c_str());
    const auto file = dir.getChildFile("round trip.nordprog");

    std::vector<float> stored;
    {
        const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
        NordVstProcessor& processor = *owner;
        // Move a control of each kind, and move them off their defaults so a
        // load that quietly did nothing would look like a failure rather than
        // like a pass.
        for (const auto& [id, value] :
             std::vector<std::pair<const char*, float>>{
                 {"synth.a.level", 0.31f},
                 {"synth.b.on", 1.0f},
                 {"synth.b.attack", 0.77f},   // a layer B control (ticket 19)
             })
            if (auto* param = processor.state().getParameter(id))
                param->setValueNotifyingHost(value);
        if (auto* param = processor.state().getParameter("synth.zone"))
            param->setValueNotifyingHost(param->convertTo0to1(2.0f));

        stored = snapshot(processor);
        check(processor.saveProgram(file), "a program writes to its file");
        check(file.existsAsFile(), "and the file is there afterwards");
        check(file.getSize() > 0, "with something in it");
    }

    {
        // A **fresh processor**, which is the case that matters: loading into
        // the one that saved could pass while carrying state in members the
        // file never held.
        const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
        NordVstProcessor& processor = *owner;
        const auto fresh = snapshot(processor);
        check(fresh != stored, "a new instance starts somewhere else");

        check(processor.loadProgram(file), "the program loads back");
        const auto restored = snapshot(processor);
        check(restored.size() == stored.size(),
              "the same number of parameters came back");
        std::size_t wrong = 0;
        for (std::size_t i = 0; i < restored.size() && i < stored.size(); ++i)
            if (std::abs(restored[i] - stored[i]) > 1.0e-6f) ++wrong;
        check(wrong == 0, std::to_string(wrong)
                              + " parameters did not survive the round trip");

        // the MENU list's place: the program opened, kept by the host's state
        check(processor.programName().isNotEmpty() && processor.programName() == NordVstProcessor::programKey(file),
              "the processor names the program it opened");
        juce::MemoryBlock state;
        processor.getStateInformation(state);
        const auto other = std::make_unique<NordVstProcessor>();
        check(other->programName().isEmpty(), "calibration: a new instance names no program");
        other->setStateInformation(state.getData(), int(state.getSize()));
        check(other->programName() == processor.programName(), "and the host's state carries that name");
    }

    {
        const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
        NordVstProcessor& processor = *owner;
        check(!processor.loadProgram(dir.getChildFile("no such.nordprog")),
              "loading a program that is not there fails rather than throws");
    }

    {
        // A project saved on a program whose file is gone since opens with the MENU screen saying so
        // (patch-nav ticket 03); the file lives outside the content, so its name is its full path.
        const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
        NordVstProcessor& processor = *owner;
        processor.loadProgram(file);
        check(processor.programFile() == file, "a program outside the content is named by its full path");
        juce::MemoryBlock state;
        processor.getStateInformation(state);
        const auto reopened = std::make_unique<NordVstProcessor>();
        reopened->setStateInformation(state.getData(), int(state.getSize()));
        check(reopened->importNote().isEmpty(), "calibration: with the file there, no note");
        file.deleteFile();
        reopened->setStateInformation(state.getData(), int(state.getSize()));
        check(reopened->importNote() == "round trip: file not found", "with it gone, the note names it: "
                                                                          + reopened->importNote().toStdString());
#if JUCE_WINDOWS   // the guard is Windows's: elsewhere a path from a root is an ordinary local one
        // a project naming a network path, in any of its spellings: not looked at (no file, no note)
        for (const char* name : {"\\\\nordvst-test-host\\share\\x.nordprog", "//nordvst-test-host/share/x.nordprog",
                                 "/\\nordvst-test-host\\share\\x.nordprog", "\\/nordvst-test-host/share/x.nordprog"}) {
            auto tree = juce::ValueTree::readFromData(state.getData(), state.getSize());
            tree.setProperty("program", name, nullptr);
            juce::MemoryOutputStream unc;
            tree.writeToStream(unc);
            reopened->setStateInformation(unc.getData(), int(unc.getDataSize()));
            check(reopened->programFile() == juce::File() && reopened->importNote().isEmpty(),
                  std::string("a network path is not looked at: ") + name);
        }
#endif
    }

    {
        // The scan reads the folder it is handed and writes nothing: a test run leaves the user's
        // Documents alone (a test that builds the editor hands it its own patch folder)
        const auto patches = dir.getChildFile("no patch folder");
        NordVstProcessor::scanPatches(patches);
        check(!patches.exists(), "the scan creates no patch folder");
    }

    {
        // A stored program carries its place (patch-nav ticket 08): the scan puts it there, and one
        // stored without a place (before ticket 08) opens and is placed by name. Loading the placed
        // one and storing its session again carries no place: the place is the file's, not the state's.
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& processor = *owner;
        const auto patches = dir.getChildFile("patches");
        const auto placed = patches.getChildFile("Mes programmes/zz placed.nordprog");
        const auto old = patches.getChildFile("Mes programmes/aa old.nordprog");
        check(processor.saveProgram(placed, nordvst::ns4::Place{1, 5}) && processor.saveProgram(old),
              "two programs stored, one with a place");
        const auto sources = NordVstProcessor::scanPatches(patches);
        const auto* mine = nordvst::ns4::named(sources, "Mes programmes");
        const auto name = [&](int bank, int slot) {
            return mine ? mine->of(nordvst::ns4::PatchKind::program)[std::size_t(bank)][std::size_t(slot)].filename().string()
                        : std::string();
        };
        check(name(1, 5) == "zz placed.nordprog", "the placed one at B:16, its place");
        check(name(0, 0) == "aa old.nordprog", "the one with no place by name, the first free slot");
        check(processor.loadProgram(old), "the one with no place opens");
        check(processor.loadProgram(placed), "the placed one opens");
        const auto tree = processor.stateTree();
        check(!tree.hasProperty(NordVstProcessor::kBankProperty) && !tree.hasProperty(NordVstProcessor::kSlotProperty),
              "and the session's state carries no place");

        // its category (ticket 24), the file's alone
        check(processor.saveProgram(placed, nordvst::ns4::Place{1, 5}, 45) && NordVstProcessor::categoryOf(placed) == 45, "a category stored");
        check(!NordVstProcessor::categoryOf(old) && !NordVstProcessor::categoryOf(dir.getChildFile("no such.nordprog")), "calibration: none in one without");
        check(processor.loadProgram(placed) && !processor.stateTree().hasProperty(NordVstProcessor::kCategoryProperty), "the session's state carries none");
        check(processor.saveProgram(old) && !NordVstProcessor::categoryOf(old), "so another program stored from it has none");
    }

    {
        // What is the instance's, not the sound's: MASTER LEVEL (manual p. 38), BYPASS, PANIC, the MORPH ASSIGN
        // lamps, the display's page. A program neither stores nor moves it, nor does one stored with it before;
        // a project keeps it. What the sound is made of besides its layers stays the program's.
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& processor = *owner;
        static constexpr const char* kInstance[] = {"master.level", "plugin.bypass", "plugin.panic", "plugin.midi", "plugin.size", "clock.tap", "program.select",
                                                    "host.fxa", "morph.wheel", "morph.at", "morph.ctrlped", "synth.waveform", "synth.fenv", "synth.lfo.menu", "synth.w2.osc"};
        static constexpr const char* kSound[] = {"clock.tempo", "clock.kbs", "transp.on", "transp.value", "split.on", "synth.focus", "piano.focus", "fx.focus",
                                                 "synth.fx.group", "synth.filter.group", "fx.global.delay", "fx.on", "synth.kb.hold"};
        const auto param = [](NordVstProcessor& p, const char* id) { return p.state().getParameter(id); };
        const auto all = [&](NordVstProcessor& p, const auto& ids) {
            std::vector<float> v;
            for (const char* id : ids) v.push_back(param(p, id)->getValue());
            return v;
        };
        // PANIC apart, whose press the processor answers
        const auto put = [&](NordVstProcessor& p, const auto& ids, float value) {
            for (const char* id : ids)
                if (std::string(id) != "plugin.panic") param(p, id)->setValueNotifyingHost(value);
        };
        const auto treeOf = [](const juce::File& f) {
            juce::MemoryBlock block;
            f.loadFileAsData(block);
            return juce::ValueTree::readFromData(block.getData(), block.getSize());
        };
        put(processor, kInstance, 1.0f), put(processor, kSound, 1.0f);
        const auto sound = all(processor, kSound);
        const auto now = dir.getChildFile("instance.nordprog"), before = dir.getChildFile("instance before.nordprog");
        check(processor.saveProgram(now), "a program stored with BYPASS on");
        int held = 0, lost = 0;
        for (const char* id : kInstance) held += treeOf(now).getChildWithProperty("id", id).isValid();
        for (const char* id : kSound) lost += !treeOf(now).getChildWithProperty("id", id).isValid();
        check(held == 0, std::to_string(held) + " of the instance's settings in the file");
        check(lost == 0, std::to_string(lost) + " of the sound's missing from it");
        // as it was stored until now: the whole state, PANIC caught on
        auto whole = processor.stateTree();
        check(float(whole.getChildWithProperty("id", "plugin.bypass")["value"]) == 1.0f, "calibration: the state holds BYPASS");
        whole.getChildWithProperty("id", "plugin.panic").setProperty("value", 1.0f, nullptr);
        juce::MemoryOutputStream bytes;
        whole.writeToStream(bytes);
        check(before.replaceWithData(bytes.getData(), bytes.getDataSize()), "a program as stored before");
        for (const auto& file : {now, before}) {
            put(processor, kInstance, 0.0f), put(processor, kSound, 0.0f);
            param(processor, "master.level")->setValueNotifyingHost(0.8f);
            const auto mine = all(processor, kInstance);
            check(processor.loadProgram(file) && all(processor, kInstance) == mine, file.getFileNameWithoutExtension().toStdString() + ": opened, it leaves the instance's settings");
            check(all(processor, kSound) == sound, "and brings the sound's");
        }
        put(processor, kInstance, 1.0f);
        param(processor, "master.level")->setValueNotifyingHost(0.42f);
        juce::MemoryBlock project;
        processor.getStateInformation(project);
        const auto reopened = std::make_unique<NordVstProcessor>();
        reopened->setStateInformation(project.getData(), int(project.getSize()));
        // MORPH ASSIGN's keys apart: an assignment under way is no setting
        constexpr const char* kKeys[] = {"morph.wheel", "morph.at", "morph.ctrlped"};
        check(all(*reopened, kKeys) == std::vector<float>(3, 0.0f), "a project opens with no MORPH ASSIGN key lit");
        put(processor, kKeys, 0.0f);
        check(all(*reopened, kInstance) == all(processor, kInstance), "and keeps the others");
    }

    {
        // The Stage 4's E (manual p. 13): on from the first change of what a program stores, not put out by the
        // value's return (OS v1.66, run 2026-12-16); out on a load and a STORE; a project keeps it.
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& p = *owner;
        const auto set = [&](const char* id, float value) { p.state().getParameter(id)->setValueNotifyingHost(value); };
        const auto file = dir.getChildFile("edited.nordprog");
        set("synth.b.attack", 1.0f);
        check(p.edited() && p.saveProgram(file) && p.loadProgram(file) && !p.edited(), "a program stored while edited, then opened: no E");
        for (const char* id : {"master.level", "plugin.bypass", "plugin.panic", "morph.wheel", "synth.waveform", "synth.focus", "piano.focus", "fx.focus", "synth.fx.focus"})
            for (const float v : {1.0f, 0.0f, 0.7f}) set(id, v);
        check(!p.edited(), "MASTER LEVEL, BYPASS, a MORPH ASSIGN lamp, a page, a focus: none lights it");
        const auto lights = [&](const std::string& what, const auto& change) {
            check(p.loadProgram(file) && !p.edited(), "opened again: out");
            change();
            check(p.edited(), what + " lights it");
        };
        for (const char* id : {"synth.b.attack", "clock.tempo", "transp.value", "split.on", "synth.fx.group", "fx.global.delay", "fx.on", "synth.a.smpflt.on", "synth.c.voice.prio"})
            lights(id, [&] { set(id, p.state().getParameter(id)->getValue() > 0.5f ? 0.0f : 1.0f); });
        lights("a split point", [&] {
            auto split = p.split();
            split.position[1] = split.position[1] == 4 ? 5 : 4;
            p.setSplit(split);
        });
        lights("a Morph", [&] { p.setMorphDepth(nordvst::panel::MorphSource::wheel, "synth.a.filter.freq", 0.5f); });
        check(p.loadProgram(file), "opened again");
        const float was = p.state().getParameter("synth.b.attack")->getValue();
        set("synth.b.attack", was > 0.5f ? 0.0f : 1.0f), set("synth.b.attack", was);
        check(p.edited(), "the value put back: still on, as the Stage 4's");
        juce::MemoryBlock project;
        p.getStateInformation(project);
        const auto again = std::make_unique<NordVstProcessor>();
        again->setStateInformation(project.getData(), int(project.getSize()));
        check(again->edited(), "a project reopened keeps it");
        check(p.saveProgram(file), "stored");
        p.nameProgram(file);
        check(!p.edited(), "STORE puts it out");
        p.getStateInformation(project);
        again->setStateInformation(project.getData(), int(project.getSize()));
        check(!again->edited(), "and a project saved then opens without it");
        // what it costs a host's automation: the same write on a parameter it watches and on one it does not
        const auto each = [&](const char* id) {
            constexpr int n = 200000;
            auto* param = p.state().getParameter(id);
            const auto start = juce::Time::getHighResolutionTicks();
            for (int i = 0; i < n; ++i) param->setValue(i & 1 ? 0.25f : 0.75f), param->sendValueChangedMessageToListeners(i & 1 ? 0.25f : 0.75f);
            return juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * 1.0e9 / n;
        };
        const double bare = each("master.level"), watched = each("clock.tempo");
        std::cout << "  a parameter written: " << bare << " ns, watched for the E " << watched << " ns\n";
    }

    {
        // TRANSPOSE (patch-nav ticket 27): STORE writes it. A program stored before version 10 with TRANSP's
        // lamp lit, which moved nothing, opens untransposed, whatever the instance had on.
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& processor = *owner;
        const auto set = [&](const char* id, float value) {
            auto* p = processor.state().getParameter(id);
            p->setValueNotifyingHost(p->convertTo0to1(value));
        };
        const auto is = [&](float on, float value) {
            return processor.state().getRawParameterValue("transp.on")->load() == on && processor.state().getRawParameterValue("transp.value")->load() == value;
        };
        set("transp.on", 1.0f), set("transp.value", 9.0f);   // +3
        const auto stored = dir.getChildFile("transposed.nordprog"), before = dir.getChildFile("lamp lit.nordprog");
        check(processor.saveProgram(stored), "a program stored transposed");
        juce::MemoryBlock block;
        check(stored.loadFileAsData(block), "read back");
        auto tree = juce::ValueTree::readFromData(block.getData(), block.getSize());
        tree.setProperty("stateVersion", 9, nullptr);
        tree.removeChild(tree.getChildWithProperty("id", "transp.value"), nullptr);
        check(float(tree.getChildWithProperty("id", "transp.on")["value"]) == 1.0f, "calibration: the old one holds its lamp lit");
        juce::MemoryOutputStream bytes;
        tree.writeToStream(bytes);
        check(before.replaceWithData(bytes.getData(), bytes.getDataSize()), "one as version 9 stored it");
        check(processor.loadProgram(before) && is(0.0f, 7.0f), "it opens untransposed, at +1");
        check(processor.loadProgram(stored) && is(1.0f, 9.0f), "the one stored transposed opens on, at +3");
    }

    {
        // The Morphs go with the program (patch-nav ticket 25): one stored, another opened over it,
        // the first opened again, the same depths and only those. The host's state is the same tree.
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& processor = *owner;
        const auto none = dir.getChildFile("morphs none.nordprog");
        const auto first = dir.getChildFile("morphs a.nordprog");
        const auto second = dir.getChildFile("morphs b.nordprog");
        check(processor.saveProgram(none), "a program with no Morph stored");
        processor.setMorphDepth(MorphSource::wheel, "synth.a.filter.freq", 0.1f);
        processor.setMorphDepth(MorphSource::pedal, "synth.a.filter.freq", -1.0f);
        processor.setMorphDepth(MorphSource::aftertouch, "piano.b.reverb.mix", 41.0f / 127.0f);
        processor.setMorphDepth(MorphSource::wheel, "master.level", -0.5f);
        const auto ofFirst = morphs(processor);
        check(ofFirst.size() == 4, "calibration: four Morphs set");
        check(processor.saveProgram(first), "a program with Morphs stored");

        check(processor.loadProgram(none), "the one with none opens");
        check(morphs(processor).empty(), "and clears the Morphs of the one before");
        processor.setMorphDepth(MorphSource::wheel, "synth.a.filter.freq", 0.7f);
        processor.setMorphDepth(MorphSource::wheel, "synth.c.level", 0.25f);
        const auto ofSecond = morphs(processor);
        check(processor.saveProgram(second), "another with Morphs stored");

        check(processor.loadProgram(first) && morphs(processor) == ofFirst,
              "the first opens with its Morphs, and only those");
        check(processor.loadProgram(second) && morphs(processor) == ofSecond, "and so does the second");

        // saved again from a session that opened one: a depth cleared since does not come back
        processor.setMorphDepth(MorphSource::wheel, "synth.c.level", 0.0f);
        juce::MemoryBlock state;
        processor.getStateInformation(state);
        const auto reopened = std::make_unique<NordVstProcessor>();
        reopened->setStateInformation(state.getData(), int(state.getSize()));
        check(morphs(*reopened) == morphs(processor) && morphs(*reopened).size() == 1,
              "a project reopens with its Morphs, the cleared one gone");

        // a state from before ticket 25 holds none
        auto tree = juce::ValueTree::readFromData(state.getData(), state.getSize());
        const auto saved = tree.getChildWithName(NordVstProcessor::kMorphsChild);
        check(saved.isValid(), "calibration: the state holds its Morphs");
        tree.removeChild(saved, nullptr);
        juce::MemoryOutputStream before;
        tree.writeToStream(before);
        reopened->setStateInformation(before.getData(), int(before.getDataSize()));
        check(morphs(*reopened).empty(), "a state from before opens with no Morph");
    }

    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
