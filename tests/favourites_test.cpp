// The browser's favourites (post-v1 ticket 09, source/plugin/Favourites.h): kept in their file, set by
// two instances without one losing the other's, found again once moved, kept once missing, and a file
// that cannot be read left as a copy. All in a folder of the run's own.

#include "../source/plugin/Favourites.h"
#include "temp_folder.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << '\n';
    if (!ok) ++failures;
}

}  // namespace

int main() {
    using nordvst::Favourite;
    using nordvst::Favourites;
    using List = std::vector<Favourite>;
    const TempFolder temp("nordvst_favourites");
    const juce::File dir(temp.path.wstring().c_str());
    const auto file = dir.getChildFile("Nord VST").getChildFile("favourites.xml");

    const Favourite grand{"programs", "Usine", "Grand & <Upright>.ns4p"};
    const Favourite strings{"samples", "", juce::String::fromUTF8("Cordes \xc3\xa9t\xc3\xa9.nsmp4")};
    const Favourite pad{"presets.synth", "Mes programmes", "Pad.ns4y"};

    {
        Favourites a(file), b(file);
        check(a.all().empty() && !file.exists(), "no file: no favourites, and none written by looking");
        check(a.set(grand, true) && a.all() == List{grand} && file.existsAsFile(), "one set is written");
        check(Favourites(file).all() == List{grand}, "and read back, whatever its name holds");

        // b has not seen a's: its own write keeps it
        const int before = b.revision();
        check(b.set(strings, true) && b.all() == List{grand, strings}, "an instance that had not seen the first adds its own to it");
        check(b.revision() != before, "and says its list changed");
        const int seen = a.revision();
        a.refresh();
        check(a.all() == List{grand, strings} && a.revision() != seen, "the first sees it once it looks");
        const int now = a.revision();
        a.refresh();
        check(a.revision() == now, "looking again at the same file changes nothing");

        check(a.set(grand, true) && a.all().size() == 2, "set twice, there once");
        check(b.set(grand, false) && b.all() == List{strings} && Favourites(file).all() == List{strings}, "cleared, the other stays");
    }

    // a file that cannot be read: no favourites, and a copy before it is written over
    const auto copy = file.getSiblingFile("favourites (unreadable).xml");
    {
        Favourites a(file);
        a.set(pad, true);
        const auto half = file.loadFileAsString().dropLastCharacters(30);
        file.replaceWithText(half);
        Favourites b(file);
        check(b.all().empty() && file.loadFileAsString() == half && !copy.exists(), "half a file: no favourites, and looking leaves it as it is");
        check(b.set(grand, true) && b.all() == List{grand}, "one can be set again");
        check(copy.loadFileAsString() == half, "the half file is kept beside it");
        file.replaceWithText("not a list");
        check(b.set(pad, true) && copy.loadFileAsString() == half && file.getParentDirectory().getNumberOfChildFiles(juce::File::findFiles) == 3,
              "a second one is kept too, the first copy untouched");
        file.replaceWithText("<SETTINGS/>");
        b.refresh();
        check(b.all().empty(), "nor is another kind of file a list");
    }

    // what this version does not know stays in the file
    {
        file.replaceWithText("<FAVOURITES><FAVOURITE kind=\"organs\" source=\"X\" name=\"Y\" colour=\"red\"/><LATER a=\"1\"/></FAVOURITES>");
        Favourites a(file);
        a.set(pad, true);
        const auto text = file.loadFileAsString();
        check(text.contains("colour=\"red\"") && text.contains("<LATER a=\"1\"/>") && text.contains("Pad.ns4y"), "a star set leaves the file's other entries as they were");
    }

    // no file at all: a tool, or a test
    {
        Favourites none;
        check(none.set(pad, true) && none.all() == List{pad} && none.set(pad, false) && none.all().empty(), "without a file, a list all the same");
    }

    // which files they stand for
    {
        const Favourite movedPad{"presets.synth", "Divers", "Pad.ns4y"};
        const Favourite otherPad{"presets.synth", "Usine", "Pad.ns4y"};
        const Favourite sampleNamedPad{"samples", "", "Pad.ns4y"};
        using Found = std::vector<std::vector<int>>;
        check(nordvst::found({pad}, {grand, pad, otherPad}) == Found{{1}}, "the one of its source");
        check(nordvst::found({pad}, {grand, movedPad}) == Found{{1}}, "one moved, by its name");
        check(nordvst::found({pad, otherPad}, {otherPad}) == Found{{}, {0}}, "but not another favourite's file");
        check(nordvst::found({pad}, {grand, sampleNamedPad}) == Found{{}}, "nor another kind's: missing");
    }

    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
