#pragma once
// The browser's favourites (post-v1 ticket 09): programs, presets, pianos and samples the user starred,
// shared by every project and every instance. Each is kept by its kind, its source and its file's name:
// one moved to another source is found by its name, one gone from the library stays in the list.
//
// The file, favourites.xml, sits beside settings.xml and apart from it, so RESET leaves it alone. A star
// is set or cleared by reading the file again, changing that one entry and replacing the file, all under
// a lock that other processes take too: no instance writes over another's. A file that cannot be read
// gives no favourites, and is copied beside itself before the first write over it. Message thread only.

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace nordvst {

struct Favourite {
    juce::String kind, source, name;   // the list it is of, its source in it (none for a raw sound), its file's name
    bool operator==(const Favourite&) const = default;
};

/** For each of `favourites`, the `items` it stands for: those of its kind, source and name, else, once
    moved, the first of its kind and name that is no other favourite. None: missing from the library. */
[[nodiscard]] inline std::vector<std::vector<int>> found(const std::vector<Favourite>& favourites, const std::vector<Favourite>& items) {
    std::vector<std::vector<int>> all(favourites.size());
    std::vector<bool> taken(items.size());
    // the names first: they tell most apart
    for (std::size_t f = 0; f < favourites.size(); ++f)
        for (std::size_t i = 0; i < items.size(); ++i)
            if (items[i].name == favourites[f].name && items[i] == favourites[f]) all[f].push_back(int(i)), taken[i] = true;
    for (std::size_t f = 0; f < favourites.size(); ++f)
        for (std::size_t i = 0; i < items.size() && all[f].empty(); ++i)
            if (!taken[i] && items[i].name == favourites[f].name && items[i].kind == favourites[f].kind) all[f].push_back(int(i)), taken[i] = true;
    return all;
}

class Favourites {
public:
    /** Those of `file`; with none, a list that lasts as long as this object (a tool's, a test's). */
    explicit Favourites(juce::File file = {}) : file_(std::move(file)) { refresh(); }

    [[nodiscard]] const std::vector<Favourite>& all() const { return list_; }   // in the order they were set
    /** Another number each time the list may have changed. */
    [[nodiscard]] int revision() const { return revision_; }

    /** Reads the file again if it changed since: another process's star. */
    void refresh() {
        if (file_ == juce::File() || stampOf() == stamp_) return;
        juce::InterProcessLock lock(lockName());
        if (!lock.enter(kReadWaitMs)) return;   // being written: the next call reads it
        const auto stamp = stampOf();
        const auto read = load();
        if (read.state == State::busy) return;
        stamp_ = stamp;
        take(read.xml.get());
    }

    /** Sets or clears one; false, and nothing changed, when it could not be written. */
    bool set(const Favourite& f, bool on) {
        if (file_ == juce::File()) {
            std::erase(list_, f);
            if (on) list_.push_back(f);
            revision_ = ++revisions_;
            return true;
        }
        juce::InterProcessLock lock(lockName());
        if (!lock.enter(kWriteWaitMs)) return false;
        auto read = load();
        if (read.state == State::busy) return false;
        if (read.state == State::unreadable && !file_.copyFileTo(file_.getSiblingFile("favourites (unreadable).xml").getNonexistentSibling())) return false;
        if (read.xml == nullptr) read.xml = std::make_unique<juce::XmlElement>(kTag);
        // this one entry: whatever else the file holds stays
        for (auto* e = read.xml->getFirstChildElement(); e != nullptr;) {
            auto* const next = e->getNextElement();
            if (e->hasTagName(kEntry) && entry(*e) == f) read.xml->removeChildElement(e, true);
            e = next;
        }
        if (on) {
            auto* e = read.xml->createNewChildElement(kEntry);
            e->setAttribute(kKind, f.kind), e->setAttribute(kSource, f.source), e->setAttribute(kName, f.name);
        }
        file_.getParentDirectory().createDirectory();
        if (!read.xml->writeTo(file_)) return false;   // through a temporary file: never half written
        stamp_ = stampOf();
        take(read.xml.get());
        return true;
    }

private:
    static constexpr int kReadWaitMs = 0, kWriteWaitMs = 500;
    static constexpr const char *kTag = "FAVOURITES", *kEntry = "FAVOURITE", *kKind = "kind", *kSource = "source", *kName = "name";

    enum class State { read, unreadable, busy };   // read: no list when there is no file
    struct Read {
        State state;
        std::unique_ptr<juce::XmlElement> xml;
    };
    [[nodiscard]] Read load() const {
        if (!file_.existsAsFile()) return {State::read, nullptr};
        juce::FileInputStream in(file_);
        if (!in.openedOk()) return {State::busy, nullptr};   // another program holds it: not damaged for that
        auto xml = juce::parseXML(in.readEntireStreamAsString());
        if (xml == nullptr || !xml->hasTagName(kTag)) return {State::unreadable, nullptr};
        return {State::read, std::move(xml)};
    }
    static Favourite entry(const juce::XmlElement& e) {
        return {e.getStringAttribute(kKind), e.getStringAttribute(kSource), e.getStringAttribute(kName)};
    }
    void take(const juce::XmlElement* xml) {
        list_.clear();
        if (xml != nullptr)
            for (const auto* e : xml->getChildWithTagNameIterator(kEntry)) list_.push_back(entry(*e));
        revision_ = ++revisions_;
    }
    // when the file was written, and how long it is; none of it when there is no file
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> stampOf() const { return {file_.getLastModificationTime().toMilliseconds(), file_.getSize()}; }
    [[nodiscard]] juce::String lockName() const { return "Nord VST favourites " + juce::String::toHexString(file_.getFullPathName().toLowerCase().hashCode64()); }

    juce::File file_;
    std::vector<Favourite> list_;
    std::pair<std::int64_t, std::int64_t> stamp_{-1, -1};
    inline static int revisions_ = 0;
    int revision_ = ++revisions_;
};

}  // namespace nordvst
