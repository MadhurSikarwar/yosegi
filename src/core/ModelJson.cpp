#include "Automation.h"
#include "Encode.h"
#include <set>

namespace yosegi
{
namespace
{
struct Obj
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    template <typename T> Obj& operator() (const char* k, const T& v) { o->setProperty (k, var (v)); return *this; }
    operator var() const { return var (o.get()); }
};
template <typename V, typename F> var list (const V& v, F f) { juce::Array<var> a; for (auto& x : v) a.add (f (x)); return a; }
/* ---------- reading ----------
   A project may come from anywhere, so nothing in it is taken on trust. Numbers are held to what can be worked with, lists to a length that fits in memory, and what is not of the right kind counts as missing. */
int64 whole (const var& v, int64 lo, int64 hi, int64 def) { if (v.isInt() || v.isInt64()) return juce::jlimit (lo, hi, (int64) v); if (! v.isDouble()) return def; const double d = v; return d >= (double) lo && d <= (double) hi ? (int64) d : def; }
double real (const var& v, double lo, double hi, double def) { if (! v.isDouble() && ! v.isInt() && ! v.isInt64()) return def; const double d = v; return std::isfinite (d) ? juce::jlimit (lo, hi, d) : def; }
template <typename E> E pick (const var& v, E last, E def = {}) { const auto i = whole (v, -1, 1000, (int) def); return i >= 0 && i <= (int) last ? (E) i : def; }
double num (const var& v, const char* k, double lo, double hi, double def) { return real (v[k], lo, hi, def); }
int number (const var& v, const char* k, int lo, int hi, int def) { return (int) whole (v[k], lo, hi, def); }
int64 frames (const var& v, const char* k) { return whole (v[k], 0, maxFrames, 0); }
int64 offset (const var& v) { return whole (v, -maxFrames, maxFrames, 0); }
bool flag (const var& v, const char* k, bool def = false) { auto& x = v[k]; return x.isBool() || x.isInt() || x.isInt64() ? (bool) x : def; }
String words (const var& v, int most = 500) { return v.isString() ? v.toString().substring (0, most) : String(); }
String path (const var& v) { return words (v, 32000); }
template <typename F> void each (const var& v, int most, const char* what, F f) { auto* a = v.getArray(); if (! a) return; if (a->size() > most) throw std::runtime_error (("This project has more " + String (what) + " than Yosegi can open").toStdString()); for (auto& x : *a) f (x); }

var toVar (const Source& s) { return Obj() ("path", s.path) ("frames", s.frames) ("channels", s.channels); }
Source source (const var& v) { return { path (v["path"]), frames (v, "frames"), number (v, "channels", 1, 2, 2) }; }

var toVar (const Effect& e)
{
    Obj p; for (size_t i = 0; i < e.params.size(); ++i) p (spec (e.type).params[i].key, e.params[i]);
    Obj o; o ("id", e.id) ("type", String (spec (e.type).key)) ("bypass", e.bypass) ("params", (var) p);
    if (! e.bands.empty()) o ("bands", list (e.bands, [] (auto& b) -> var { return Obj() ("type", (int) b.type) ("freq", b.freq) ("gain", b.gain) ("q", b.q) ("slope", b.slope) ("on", b.on) ("channel", b.channel) ("move", b.move) ("threshold", b.threshold); }));
    if (e.noise) o ("noise", juce::Base64::toBase64 (e.noise->data(), e.noise->size() * sizeof (float)));
    if (e.type == FxType::plugin) o ("pluginName", e.pluginName) ("plugin", e.plugin) ("state", e.state);
    if (e.impulse.frames > 0) o ("impulse", toVar (e.impulse)) ("impulsePath", e.impulsePath);
    if (e.sidechain.isNotEmpty()) o ("sidechain", e.sidechain);
    return o;
}

std::optional<Effect> effect (const var& v)
{
    const auto key = v["type"].toString();
    for (auto& s : allSpecs())
    {
        if (key != s.key) continue;
        auto e = makeEffect (s.type); if (const auto id = words (v["id"]); id.isNotEmpty()) e.id = id; e.bypass = flag (v, "bypass");
        for (size_t i = 0; i < s.params.size(); ++i) e.params[i] = num (v["params"], s.params[i].key, s.params[i].min, s.params[i].max, s.params[i].def);
        if (v["bands"].isArray())
        {
            e.bands.clear();
            each (v["bands"], 200, "bands in an equaliser", [&e] (const var& x) { auto n = makeBand (pick (x["type"], BandType::notch), num (x, "freq", 10, 96000, 1000), num (x, "gain", -36, 36, 0), num (x, "q", 0.05, 60, 1)); n.slope = number (x, "slope", 6, 96, 24); n.on = flag (x, "on", true); n.channel = number (x, "channel", 0, 4, 0); n.move = num (x, "move", -24, 24, 0); n.threshold = num (x, "threshold", -90, 0, -30); e.bands.push_back (n); });
        }
        if (juce::MemoryOutputStream m; v["noise"].isString() && v["noise"].toString().getNumBytesAsUTF8() < 1 << 17 && juce::Base64::convertFromBase64 (m, v["noise"].toString()))
        { std::vector<float> f (m.getDataSize() / sizeof (float)); if (! f.empty()) std::memcpy (f.data(), m.getData(), f.size() * sizeof (float)); if (std::all_of (f.begin(), f.end(), [] (float x) { return std::isfinite (x) && std::abs (x) < 1000; })) e.noise = std::make_shared<const std::vector<float>> (std::move (f)); }
        e.pluginName = words (v["pluginName"]); e.plugin = words (v["plugin"], 1 << 16); if (v["state"].isString()) e.state = v["state"].toString(); e.sidechain = words (v["sidechain"]); if (v["impulse"].isObject()) { e.impulse = source (v["impulse"]); e.impulsePath = path (v["impulsePath"]); }
        return e;
    }
    return {};
}

var toVar (const std::vector<SpectralEdit>& v) { return list (v, [] (auto& e) -> var { return Obj() ("id", e.id) ("start", e.start) ("end", e.end) ("low", e.low) ("high", e.high) ("gainDb", e.gainDb) ("fft", e.fftSize) ("heal", e.heal) ("path", list (e.path, [] (auto& d) -> var { return juce::Array<var> { d.frame, d.hz, d.reach, d.octaves, d.begins }; })); }); }
std::vector<SpectralEdit> editsFrom (const var& v)
{
    std::vector<SpectralEdit> r; each (v, 20000, "spectral edits in a clip", [&r] (const var& e)
    {
        r.push_back ({ words (e["id"]), frames (e, "start"), frames (e, "end"), num (e, "low", 0, 200000, 0), num (e, "high", 0, 200000, 0), num (e, "gainDb", -240, 60, 0), juce::nextPowerOfTwo (number (e, "fft", 256, 32768, 2048)), {}, flag (e, "heal") });
        each (e["path"], 500000, "points in a brush stroke", [&r] (const var& d) { if (d.size() == 5 && real (d[1], 0, 200000, 0) > 0) r.back().path.push_back ({ offset (d[0]), real (d[1], 0, 200000, 0), real (d[2], 0, (double) maxFrames, 0), real (d[3], 0, 20, 0), (bool) d[4] }); });
    }); return r;
}

var toVar (const Clip& c)
{
    Obj o; o ("id", c.id) ("name", c.name) ("mediaId", c.mediaId) ("start", c.start) ("offset", c.offset) ("length", c.length) ("fadeIn", c.fadeIn) ("fadeOut", c.fadeOut) ("gainDb", c.gainDb)
        ("curve", (int) c.curve) ("reversed", c.reversed) ("speed", c.speed) ("semitones", c.semitones) ("keepPitch", c.keepPitch) ("evenLevel", c.evenLevel) ("source", toVar (c.source)) ("dry", toVar (c.dry))
        ("edits", toVar (c.edits));
    if (! c.effects.empty()) o ("effects", toVar (c.effects));
    if (! c.level.empty()) o ("level", list (c.level, [] (auto& q) -> var { return juce::Array<var> { q.frame, q.value }; }));
    if (c.midi) o ("midi", true) ("notes", list (c.notes, [] (auto& n) -> var { return juce::Array<var> { n.start, n.length, n.pitch, n.velocity }; })) ("controls", list (c.controls, [] (auto& k) -> var { return juce::Array<var> { k.frame, (int) k.status, (int) k.a, (int) k.b }; }));
    if (c.group.isNotEmpty()) o ("group", c.group);
    if (c.locked) o ("locked", true);
    if (! c.takes.empty()) o ("takes", list (c.takes, [] (auto& t) -> var { return Obj() ("mediaId", t.mediaId) ("name", t.name) ("shift", t.shift) ("edits", toVar (t.edits)); })) ("take", c.take);
    return o;
}

Clip clip (const var& v)
{
    Clip c; c.id = words (v["id"]); c.name = words (v["name"]); c.mediaId = words (v["mediaId"]); c.start = frames (v, "start"); c.offset = offset (v["offset"]); c.length = frames (v, "length");
    c.fadeIn = std::min (c.length, frames (v, "fadeIn")); c.fadeOut = std::min (c.length - c.fadeIn, frames (v, "fadeOut")); c.gainDb = num (v, "gainDb", -120, 60, 0); c.curve = pick (v["curve"], FadeCurve::smooth, FadeCurve::equalPower); c.reversed = flag (v, "reversed");
    c.speed = num (v, "speed", 0.25, 4, 1); c.semitones = num (v, "semitones", -24, 24, 0); c.keepPitch = flag (v, "keepPitch", true); c.evenLevel = flag (v, "evenLevel", false); c.source = source (v["source"]); c.dry = source (v["dry"]);
    c.effects = effectsFrom (v["effects"]); each (v["level"], 2000000, "points in a volume line", [&c] (const var& q) { if (q.size() == 2) c.level.push_back ({ offset (q[0]), real (q[1], -60, 24, 0) }); }); std::stable_sort (c.level.begin(), c.level.end(), [] (auto& a, auto& b) { return a.frame < b.frame; });
    if (flag (v, "midi"))
    {
        c.midi = true; c.fadeIn = c.fadeOut = 0;
        each (v["notes"], 2000000, "notes in a clip", [&c] (const var& n) { if (n.size() == 4) c.notes.push_back ({ offset (n[0]), whole (n[1], 1, maxFrames, 1), (int) whole (n[2], 0, 127, 60), (int) whole (n[3], 1, 127, 100) }); });
        each (v["controls"], 5000000, "controllers in a clip", [&c] (const var& k) { if (k.size() == 4) c.controls.push_back ({ offset (k[0]), (juce::uint8) whole (k[1], 0, 255, 0xb0), (juce::uint8) whole (k[2], 0, 127, 0), (juce::uint8) whole (k[3], 0, 127, 0) }); });
    }
    c.group = words (v["group"]); c.locked = flag (v, "locked"); c.edits = editsFrom (v["edits"]); if (v["takes"].size() > 1) { each (v["takes"], 5000, "takes in a clip", [&c] (const var& t) { c.takes.push_back ({ words (t["mediaId"]), words (t["name"]), offset (t["shift"]), editsFrom (t["edits"]) }); }); c.take = number (v, "take", 0, (int) c.takes.size() - 1, 0); }
    return c;
}

var points (const std::vector<AutoPoint>& p) { return list (p, [] (auto& a) -> var { return Obj() ("frame", a.frame) ("value", a.value); }); }
std::vector<AutoPoint> points (const var& v)
{
    std::vector<AutoPoint> p; each (v, 2000000, "points in a curve", [&p] (const var& x) { p.push_back ({ frames (x, "frame"), num (x, "value", -1e6, 1e6, 0) }); });
    std::stable_sort (p.begin(), p.end(), [] (auto& a, auto& b) { return a.frame < b.frame; }); return p;
}

var toVar (const Track& t)
{
    return Obj() ("id", t.id) ("name", t.name) ("kind", (int) t.kind) ("colour", (int64) t.colour) ("height", t.height) ("inputGainDb", t.inputGainDb) ("volumeDb", t.volumeDb) ("pan", t.pan) ("mute", t.mute) ("solo", t.solo) ("group", t.group)
        ("input", t.input) ("stereoInput", t.stereoInput) ("output", t.output) ("sends", list (t.sends, [] (auto& s) -> var { return Obj() ("bus", s.bus) ("db", s.db) ("pre", s.preFader); }))
        ("effects", toVar (t.effects)) ("clips", list (t.clips, [] (auto& c) { return toVar (c); })) ("volume", points (t.volume)) ("panning", points (t.panning)) ("lanes", list (t.lanes, [] (auto& l) -> var { return Obj() ("target", l.target) ("points", points (l.points)); }));
}

Track track (const var& v)
{
    Track t; t.id = words (v["id"]); t.name = words (v["name"]); t.kind = pick (v["kind"], Track::Kind::instrument); t.colour = (juce::uint32) whole (v["colour"], 0, 0xffffffffLL, 0) | 0xff000000; t.height = number (v, "height", 30, 600, 92);
    t.inputGainDb = num (v, "inputGainDb", -120, 60, 0); t.volumeDb = num (v, "volumeDb", -120, 24, 0); t.pan = num (v, "pan", -1, 1, 0); t.mute = flag (v, "mute"); t.solo = flag (v, "solo"); t.group = number (v, "group", 0, 8, 0); t.input = number (v, "input", 0, 1000, 0); t.stereoInput = flag (v, "stereoInput"); t.output = words (v["output"]);
    each (v["sends"], 1000, "sends on a track", [&t] (const var& s) { t.sends.push_back ({ words (s["bus"]), num (s, "db", -120, 24, 0), flag (s, "pre") }); });
    t.effects = effectsFrom (v["effects"]); each (v["clips"], 500000, "clips on a track", [&t] (const var& c) { t.clips.push_back (clip (c)); });
    t.volume = points (v["volume"]); t.panning = points (v["panning"]); each (v["lanes"], 5000, "curves on a track", [&t] (const var& l) { t.lanes.push_back ({ words (l["target"]), points (l["points"]) }); }); return t;
}

var toVar (const Media& m)
{
    Obj i; i ("codec", m.info.codec) ("container", m.info.container) ("sampleRate", m.info.sampleRate) ("channels", m.info.channels) ("bitDepth", m.info.bitDepth) ("bitRate", m.info.bitRate) ("duration", m.info.duration);
    Obj o; o ("id", m.id) ("name", m.name) ("originalPath", m.originalPath) ("hash", m.hash) ("kind", (int) m.kind) ("source", toVar (m.source)) ("info", (var) i) ("parentId", m.parentId) ("stem", m.stem) ("model", m.model); if (m.sha.isNotEmpty()) o ("sha256", m.sha); if (m.kept.isNotEmpty()) o ("keptPath", m.kept); if (m.timed) o ("sourceTiming", true); return o;
}
Media media (const var& v)
{
    Media m; m.id = words (v["id"]); m.name = words (v["name"]); m.originalPath = path (v["originalPath"]); m.kept = path (v["keptPath"]); m.hash = words (v["hash"]); if (const auto k = words (v["sha256"]); k.length() == 64 && k.containsOnly ("0123456789abcdef")) m.sha = k; m.kind = pick (v["kind"], Media::Kind::recording); m.source = source (v["source"]); auto& i = v["info"];
    m.info = { words (i["codec"]), words (i["container"]), number (i, "sampleRate", 0, 10000000, 0), number (i, "channels", 0, maxChannels, 0), number (i, "bitDepth", 0, 64, 0), number (i, "bitRate", 0, 2000000000, 0), num (i, "duration", 0, 1e9, 0) }; m.timed = (bool) v["sourceTiming"]; m.parentId = words (v["parentId"]); m.stem = words (v["stem"]); if (const auto k = words (v["model"]); safeName (k)) m.model = k; /* it becomes part of a folder's name */ return m;
}

/** Gives things a safe name that nothing else has. What had to be renamed is remembered, so that whatever refers to it still finds it. */
struct Names
{
    std::set<String> used; std::map<String, String> now;
    void own (String& id) { if (safeName (id) && used.insert (id).second) return; const auto n = newId(); used.insert (n); if (id.isNotEmpty() && ! used.contains (id)) now.emplace (id, n); id = n; }
    void follow (String& id) const { if (const auto it = now.find (id); it != now.end()) id = it->second; }
};
void tidyNames (Project& p, std::vector<Track>& tracks, Track& master, std::vector<Media>& files)
{
    Names media, places, effects; places.used.insert ("master"); std::vector<Track*> all; for (auto& t : tracks) all.push_back (&t); all.push_back (&master); if (! safeName (p.id)) p.id = newId();
    for (auto& m : files) media.own (m.id); for (auto* t : all) { if (t != &master) places.own (t->id); for (auto& e : t->effects) effects.own (e.id); } for (auto* t : all) for (auto& c : t->clips) { places.own (c.id); for (auto& e : c.effects) effects.own (e.id); }
    std::set<String> there; for (auto& t : tracks) there.insert (t.id); auto listens = [&] (Effect& e) { places.follow (e.sidechain); if (! there.contains (e.sidechain)) e.sidechain.clear(); };
    for (auto& m : files) media.follow (m.parentId); media.follow (p.reference);
    for (auto* t : all)
    {
        places.follow (t->output); for (auto& s : t->sends) places.follow (s.bus); for (auto& e : t->effects) listens (e); for (auto& c : t->clips) { media.follow (c.mediaId); for (auto& k : c.takes) media.follow (k.mediaId); for (auto& e : c.effects) listens (e); }
        for (auto& l : t->lanes) if (l.target.startsWith ("send:")) { auto id = l.target.substring (5); places.follow (id); l.target = "send:" + id; } else if (l.target.startsWith ("fx:")) { const auto was = l.target.substring (3).upToFirstOccurrenceOf (":", false, false); auto id = was; effects.follow (id); l.target = "fx:" + id + l.target.substring (3 + was.length()); }
    }
}
} // namespace

var toVar (const std::vector<Effect>& fx) { return list (fx, [] (auto& e) { return toVar (e); }); }
std::vector<Effect> effectsFrom (const var& v) { std::vector<Effect> r; each (v, 500, "effects in one place", [&r] (const var& e) { if (auto x = effect (e)) r.push_back (*x); }); return r; }

var toVar (const ExportSettings& s)
{
    Obj t; for (auto& [k, v] : s.tags) t (k.toRawUTF8(), v);
    return Obj() ("format", s.format) ("sampleRate", s.sampleRate) ("bitDepth", s.bitDepth) ("bitrate", s.bitrate) ("quality", s.quality) ("channels", s.channels) ("vbr", s.vbr) ("dither", s.dither) ("normalise", s.normalise)
        ("lufs", s.lufs) ("ceiling", s.ceiling) ("strict", s.strict) ("tail", s.tail) ("videoSize", s.videoSize) ("cover", s.cover) ("tags", (var) t);
}
ExportSettings exportFrom (const var& v)
{
    ExportSettings s; if (! v.isObject()) return s;
    s.format = format (words (v["format"])).key; /* zeros stand for "same as the file" */ s.sampleRate = number (v, "sampleRate", 0, 384000, 48000); s.bitDepth = number (v, "bitDepth", 0, 32, 24); s.bitrate = number (v, "bitrate", 32, 1024, 320); s.quality = number (v, "quality", 0, 9, 0); s.channels = number (v, "channels", 0, 2, 2); s.vbr = flag (v, "vbr"); s.dither = flag (v, "dither", true); s.normalise = flag (v, "normalise"); s.strict = flag (v, "strict");
    s.lufs = num (v, "lufs", -70, 0, -14); s.ceiling = num (v, "ceiling", -30, 0, -1); s.tail = num (v, "tail", 0, 600, 2); if (const auto z = words (v["videoSize"]); validVideoSize (z)) s.videoSize = z; s.cover = path (v["cover"]);
    if (auto* t = v["tags"].getDynamicObject(); t && t->getProperties().size() <= 1000) for (auto& p : t->getProperties()) s.tags[p.name.toString().substring (0, 200)] = words (p.value, 1 << 20);
    return s;
}

var toVar (const Project& p)
{
    return Obj() ("app", "Yosegi") ("version", 1) ("id", p.id) ("name", p.name) ("sampleRate", p.sampleRate) ("media", list (p.media, [] (auto& m) { return toVar (m.second); })) ("tracks", list (p.tracks, [] (auto& t) { return toVar (*t); })) ("master", toVar (*p.master))
        ("markers", list (p.markers, [] (auto& m) -> var { return Obj() ("id", m.id) ("label", m.label) ("frame", m.frame) ("kind", (int) m.kind); })) ("loopStart", p.loopStart) ("loopEnd", p.loopEnd) ("loop", p.loop) ("bpm", p.bpm) ("beatOffset", p.beatOffset) ("beatsPerBar", p.beatsPerBar) ("tempos", list (p.tempos, [] (auto& t) -> var { return Obj() ("frame", t.frame) ("bpm", t.bpm) ("beatsPerBar", t.beatsPerBar); })) ("crossfade", p.crossfade) ("softCuts", p.softCuts) ("reference", p.reference) ("referenceLufs", p.referenceLufs) ("export", toVar (p.exporting));
}

Project projectFrom (const var& v)
{
    if (v["app"].toString() != "Yosegi") throw std::runtime_error ("This is not a Yosegi project");
    if (whole (v["version"], 0, 1000000, 1) > 1) throw std::runtime_error ("This project was made with a newer version of Yosegi");
    Project p; p.id = words (v["id"]); p.name = words (v["name"]); p.sampleRate = number (v, "sampleRate", 8000, 384000, 48000); p.reference = words (v["reference"]);
    std::vector<Media> files; std::vector<Track> tracks; each (v["media"], 200000, "recordings", [&files] (const var& m) { files.push_back (media (m)); }); each (v["tracks"], 2000, "tracks", [&tracks] (const var& t) { tracks.push_back (track (t)); if (tracks.back().kind == Track::Kind::master) tracks.back().kind = Track::Kind::audio; });
    auto top = track (v["master"]); top.id = "master"; top.name = "Master"; top.kind = Track::Kind::master; tidyNames (p, tracks, top, files);
    for (auto& f : files) p.media[f.id] = f; for (auto& t : tracks) p.add (std::move (t)); p.master = std::make_shared<Track> (std::move (top));
    // Whatever the file says, nothing may feed itself. A link that closes a circle is dropped. Tracks are counted here instead of named, since a file can hold a great many links.
    {
        const auto count = p.tracks.size(); std::map<String, int> place; std::vector<std::vector<int>> to (count); std::vector<Track*> list; for (size_t i = 0; i < count; ++i) { list.push_back (p.edit (p.tracks[i]->id)); place[list[i]->id] = (int) i; }
        auto bus = [&] (const String& id) { const auto it = place.find (id); return it != place.end() && list[(size_t) it->second]->kind == Track::Kind::bus ? it->second : -1; }; size_t links = 0;
        for (size_t i = 0; i < count; ++i) { auto& t = *list[i]; if (bus (t.output) < 0) t.output.clear(); else to[i].push_back (bus (t.output)); std::erase_if (t.sends, [&] (auto& s) { return bus (s.bus) < 0; }); for (auto& s : t.sends) to[i].push_back (bus (s.bus)); links += t.sends.size(); } if (links > 20000) throw std::runtime_error ("This project has more sends than Yosegi can open");
        std::vector<int> seen (count, -1), next; int round = 0; auto returns = [&] (int from, int home) { ++round; next = { from }; while (! next.empty()) { const int k = next.back(); next.pop_back(); if (k == home) return true; if (std::exchange (seen[(size_t) k], round) == round) continue; for (int q : to[(size_t) k]) next.push_back (q); } return false; };
        for (size_t i = 0; i < count; ++i)
        {
            auto& t = *list[i]; auto drop = [&] (int k) { auto& v = to[i]; v.erase (std::find (v.begin(), v.end(), k)); return true; };
            if (t.output.isNotEmpty()) if (const int k = bus (t.output); returns (k, (int) i) && drop (k)) t.output.clear(); std::erase_if (t.sends, [&] (auto& s) { const int k = bus (s.bus); return returns (k, (int) i) && drop (k); });
        }
    }
    std::vector<String> all { "master" }; for (auto& t : p.tracks) all.push_back (t->id); for (auto& id : all) { auto* t = p.edit (id); tidyLanes (p, *t); for (auto& l : t->lanes) if (const auto i = laneInfo (p, *t, l.target)) for (auto& q : l.points) q.value = juce::jlimit (i->lo, i->hi, q.value); for (auto& q : t->volume) q.value = juce::jlimit (-120.0, 24.0, q.value); for (auto& q : t->panning) q.value = juce::jlimit (-1.0, 1.0, q.value); }
    each (v["markers"], 500000, "markers", [&p] (const var& m) { p.markers.push_back ({ words (m["id"]), words (m["label"]), frames (m, "frame"), pick (m["kind"], Marker::Kind::sync) }); }); { Names n; for (auto& m : p.markers) n.own (m.id); }
    p.loopStart = frames (v, "loopStart"); p.loopEnd = frames (v, "loopEnd"); p.loop = flag (v, "loop") && p.loopEnd > p.loopStart; p.bpm = num (v, "bpm", 0, 999, 0); p.beatOffset = offset (v["beatOffset"]); p.beatsPerBar = number (v, "beatsPerBar", 1, 32, 4); each (v["tempos"], 200000, "changes of tempo", [&p] (const var& t) { p.tempos.push_back ({ frames (t, "frame"), num (t, "bpm", 1, 999, 120), number (t, "beatsPerBar", 1, 32, 4) }); }); p.crossfade = flag (v, "crossfade"); p.softCuts = flag (v, "softCuts"); p.referenceLufs = num (v, "referenceLufs", -200, 20, -200); if (! p.media.contains (p.reference)) p.reference.clear(); p.exporting = exportFrom (v["export"]); // projects from before crossfades keep their sound
    return p;
}
} // namespace yosegi
