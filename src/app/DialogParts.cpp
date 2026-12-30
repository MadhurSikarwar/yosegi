#include "DialogParts.h"

namespace yosegi
{
using namespace ui; using juce::Graphics; using juce::File; using Just = juce::Justification;

/* ---------- format, loudness and presets ---------- */
struct SoundPreset { String name; std::function<void (ExportSettings&)> use; };
static const std::vector<SoundPreset>& builtin (bool ofFiles)
{
    static const std::vector<SoundPreset> v { { "Master file, WAV 24-bit", [] (auto& e) { e.format = "wav"; e.bitDepth = 24; e.dither = true; e.normalise = false; } }, { "Streaming upload, FLAC at -14 LUFS", [] (auto& e) { e.format = "flac"; e.bitDepth = 24; e.normalise = true; e.lufs = -14; e.ceiling = -1; } }, { "YouTube video at -14 LUFS", [] (auto& e) { e.format = "mp4"; e.sampleRate = 48000; e.vbr = false; e.bitrate = 320; e.normalise = true; e.lufs = -14; e.ceiling = -1; } },
        { "Podcast, MP3 192 at -16 LUFS", [] (auto& e) { e.format = "mp3"; e.sampleRate = 44100; e.vbr = false; e.bitrate = 192; e.normalise = true; e.lufs = -16; e.ceiling = -1; } }, { "Share as MP3 320", [] (auto& e) { e.format = "mp3"; e.sampleRate = 44100; e.vbr = false; e.bitrate = 320; e.normalise = false; } }, { "Broadcast, WAV at -23 LUFS", [] (auto& e) { e.format = "wav"; e.sampleRate = 48000; e.bitDepth = 24; e.normalise = true; e.lufs = -23; e.ceiling = -1; } }, { "Small file, Opus 128", [] (auto& e) { e.format = "opus"; e.sampleRate = 48000; e.vbr = true; e.bitrate = 128; e.normalise = false; } } };
    static const auto sound = [] { auto q = v; std::erase_if (q, [] (auto& p) { return p.name.contains ("video"); }); return q; }(); return ofFiles ? sound : v;
}
static constexpr const char* sizes[] { "1920x1080", "3840x2160", "1080x1080", "1080x1920" };

SoundControls::SoundControls (Session& x, ExportSettings& e, bool f) : s (x), set (e), ofFiles (f)
{
    juce::StringArray n; for (auto& q : formats()) if (! ofFiles || String (q.key) != "mp4") n.add (q.label); fileType.setItems (n); fileType.onChange = [this] { change ([this] { set.format = formats()[(size_t) fileType.index()].key; }); }; const int first = ofFiles ? 1 : 0; /* entry 0 is then "same as the file" */ auto pick = [first] (const std::vector<int>& v, int i) { return i < first ? 0 : v[(size_t) (i - first)]; };
    rate.onChange = [this, pick] { change ([&] { set.sampleRate = pick (format (set.format).rates, rate.index()); }); }; juce::StringArray ch { "Stereo", "Mono" }; if (ofFiles) ch.insert (0, "Same as the file"); channels.setItems (ch); channels.onChange = [this, pick] { change ([&] { set.channels = pick ({ 2, 1 }, channels.index()); }); }; depth.onChange = [this, pick] { change ([&] { set.bitDepth = pick (format (set.format).depths, depth.index()); }); };
    control.setItems ({ "Constant bitrate", "Variable bitrate" }); control.onChange = [this] { change ([this] { set.vbr = control.index() == 1; }); }; bitrate.onChange = [this] { change ([this] { set.bitrate = rates[(size_t) bitrate.index()]; }); }; juce::StringArray q; for (int i = 0; i < 10; ++i) q.add (String (i) + (i == 0 ? " (best)" : i == 9 ? " (smallest)" : "")); quality.setItems (q); quality.onChange = [this] { change ([this] { set.quality = quality.index(); }); }; video.setItems ({ "1920 x 1080", "3840 x 2160", "1080 x 1080, square", "1080 x 1920, vertical" }); video.onChange = [this] { change ([this] { set.videoSize = sizes[video.index()]; }); };
    dither.onClick = [this] { change ([this] { set.dither = dither.getToggleState(); }); }; normalise.onClick = [this] { change ([this] { set.normalise = normalise.getToggleState(); }); }; lufs.setRange (-40, -6, 1, "LUFS"); lufs.setTitle ("Loudness target"); lufs.onValue = [this] (double v) { change ([&] { set.lufs = v; }); }; ceiling.setRange (-9, 0, 1, "dBTP"); ceiling.setTitle ("Peak ceiling"); ceiling.onValue = [this] (double v) { change ([&] { set.ceiling = v; }); }; strict.onClick = [this] { change ([this] { set.strict = strict.getToggleState(); }); }; strict.setTooltip ("Every finished file is read back. One whose true peak is above the ceiling is made again, and if that does not help, no file is written.");
    preset.onChange = [this] { usePreset(); }; keep.onClick = [this] { const auto mine = s.exportPresets(); String name; for (int i = 1; name.isEmpty() || std::any_of (mine.begin(), mine.end(), [&] (auto& p) { return p.first == name; }); ++i) name = "My export " + String (i); s.saveExportPreset (name, set); loadPresets(); s.say ("Saved as " + name); }; drop.onClick = [this] { const int i = preset.index() - 1 - (int) builtin (ofFiles).size(); const auto mine = s.exportPresets(); if (i >= 0 && i < (int) mine.size()) { s.deletePreset ("export", mine[(size_t) i].first); loadPresets(); if (onChange) onChange(); } }; set = fit (set); loadPresets();
}
void SoundControls::addTo (juce::Component& c) { for (auto* k : std::initializer_list<juce::Component*> { &presetLabel, &preset, &keep, &fileType, &rate, &channels, &normalise, &strict }) c.addAndMakeVisible (k); for (auto* k : std::initializer_list<juce::Component*> { &drop, &depth, &control, &bitrate, &quality, &video, &dither, &lufs, &ceiling }) c.addChildComponent (k); }
ExportSettings SoundControls::fit (const ExportSettings& e) const { auto f = fitted (e, s.project().sampleRate); if (ofFiles) { if (f.format == "mp4") { f.format = "aac"; f = fitted (f, s.project().sampleRate); } if (! e.sampleRate) f.sampleRate = 0; if (! e.bitDepth) f.bitDepth = 0; if (! e.channels) f.channels = 0; } return f; }
void SoundControls::loadPresets() { juce::StringArray n { "Custom settings" }; for (auto& b : builtin (ofFiles)) n.add (b.name); for (auto& [k, v] : s.exportPresets()) n.add (k); preset.setItems (n); preset.show (0); }
void SoundControls::usePreset() { const int i = preset.index() - 1; const auto& b = builtin (ofFiles); if (i >= 0) { const auto old = set; if (i < (int) b.size()) b[(size_t) i].use (set); else { const auto mine = s.exportPresets(); set = mine[(size_t) i - b.size()].second; set.tags = old.tags; set.cover = old.cover; } set = fit (set); } if (onChange) onChange(); }
void SoundControls::change (const std::function<void()>& f) { f(); set = fit (set); preset.show (0); if (onChange) onChange(); }

void SoundControls::refresh()
{
    const auto& f = format (set.format); const bool lossy = f.lossy; const int first = ofFiles ? 1 : 0; fileType.show ((int) (&f - formats().data())); const juce::StringArray same (ofFiles ? juce::StringArray { "Same as the file" } : juce::StringArray()); int at = 0; auto r = same; for (size_t i = 0; i < f.rates.size(); ++i) { r.add (num (f.rates[i] / 1000.0, f.rates[i] % 1000 ? 1 : 0) + " kHz" + (! ofFiles && f.rates[i] == s.project().sampleRate ? " (project)" : "")); if (f.rates[i] == set.sampleRate) at = (int) i + first; } rate.setItems (r); rate.show (at); if (ofFiles) channels.changeItemText (1, set.format == "mp3" || set.normalise ? "Same, up to stereo" : "Same as the file"); /* surround does not survive these */ channels.show (set.channels ? 2 - set.channels + first : 0);
    auto d = same; at = 0; for (size_t i = 0; i < f.depths.size(); ++i) { d.add (f.depths[i] == 32 ? "32-bit float" : String (f.depths[i]) + "-bit"); if (f.depths[i] == set.bitDepth) at = (int) i + first; } depth.setItems (d); if (! lossy) depth.show (at); control.show (set.vbr ? 1 : 0); rates.clear(); for (int b : { 64, 96, 128, 160, 192, 224, 256, 320, 384, 512 }) if (b <= maxBitrate (set)) rates.push_back (b); if (std::find (rates.begin(), rates.end(), set.bitrate) == rates.end()) rates.push_back (set.bitrate); std::sort (rates.begin(), rates.end()); juce::StringArray b; for (int v : rates) b.add (String (v) + " kbps"); bitrate.setItems (b); bitrate.show ((int) (std::find (rates.begin(), rates.end(), set.bitrate) - rates.begin())); quality.show (set.quality); for (int i = 0; i < 4; ++i) if (set.videoSize == sizes[i]) video.show (i);
    const bool byQuality = lossy && set.vbr && set.format != "opus"; depth.setVisible (! lossy); dither.setVisible (! lossy && set.bitDepth != 32); dither.setButtonText (set.bitDepth ? "Dither to " + String (set.bitDepth) + "-bit" : String ("Dither where bits are lost")); control.setVisible (lossy && fixedBitrate); bitrate.setVisible (lossy && fixedBitrate && ! byQuality); quality.setVisible (byQuality && fixedBitrate); video.setVisible (set.format == "mp4"); dither.setToggleState (set.dither, juce::dontSendNotification); normalise.setToggleState (set.normalise, juce::dontSendNotification); lufs.setValue (set.lufs); ceiling.setValue (set.ceiling); lufs.setVisible (set.normalise); strict.setToggleState (set.strict, juce::dontSendNotification); ceiling.setVisible (set.normalise || set.strict); drop.setVisible (preset.index() > (int) builtin (ofFiles).size());
}
void SoundControls::enable (bool on) { for (auto* k : std::initializer_list<juce::Component*> { &preset, &keep, &drop, &fileType, &rate, &channels, &depth, &control, &bitrate, &quality, &video, &dither, &normalise, &lufs, &strict, &ceiling }) k->setEnabled (on); }
void SoundControls::placePreset (juce::Rectangle<int> top) { presetLabel.setBounds (top.removeFromLeft (52).withTrimmedTop (5)); keep.setBounds (top.removeFromRight (keep.idealWidth() + 4)); top.removeFromRight (6); if (drop.isVisible()) { drop.setBounds (top.removeFromRight (58)); top.removeFromRight (6); } preset.setBounds (top.reduced (0, 2)); }
void SoundControls::placeFormat (Column& a) { a.put ("File type", fileType); a.put ("Sample rate", rate); a.put ("Channels", channels); a.put ("Bit depth", depth); a.put ("Rate control", control); a.put ("Bitrate", bitrate); a.put ("Quality", quality); a.put ("Video size", video); if (dither.isVisible()) a.field (dither); }
void SoundControls::placeLoudness (Column& b) { b.row (normalise); b.put ("Target", lufs); b.row (strict); b.put ("Peak ceiling", ceiling); }

/* ---------- tags and artwork ---------- */
TagFields::TagFields (std::map<String, String>& tags, const String& forTitle, const String& others) { for (auto [k, l] : { std::pair { "title", "Title" }, { "artist", "Artist" }, { "album", "Album" }, { "composer", "Composer" }, { "genre", "Genre" }, { "date", "Year" }, { "comment", "Comment" } }) { auto* f = fields.add (new Field (l)); f->setText (tags[k], false); if (const auto& hint = String (k) == "title" ? forTitle : others; hint.isNotEmpty()) f->setTextToShowWhenEmpty (hint, col::faint); f->onTextChange = [&tags, f, k = String (k)] { tags[k] = f->getText(); }; } }
void TagFields::addTo (juce::Component& c) { for (auto* f : fields) c.addAndMakeVisible (f); }
void TagFields::show (bool on) { for (auto* f : fields) f->setVisible (on); }
void TagFields::place (Column& c, int h) { for (auto* f : fields) { f->setIndents (6, h < 28 ? 2 : 4); c.put (f->getTitle(), *f, h); } }

CoverPicker::CoverPicker (String& p) : path (p)
{
    addAndMakeVisible (choose); addChildComponent (clear); clear.onClick = [this] { pick ({}); };
    choose.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Choose a cover image", File::getSpecialLocation (File::userPicturesDirectory), "*.jpg;*.jpeg;*.png"); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [w = SafePointer<CoverPicker> (this)] (const juce::FileChooser& c) { if (w && c.getResult() != File()) w->pick (c.getResult().getFullPathName()); }); }; refresh();
}
void CoverPicker::pick (const String& p) { path = p; refresh(); if (onChange) onChange(); }
void CoverPicker::refresh() { const File c (path); image = c.existsAsFile() ? juce::ImageFileFormat::loadFrom (c) : juce::Image(); clear.setVisible (path.isNotEmpty()); repaint(); }
void CoverPicker::resized()
{
    // The page of an export has less room once its result stands there. Then the picture is smaller, and both buttons stand beside each other.
    auto c = getLocalBounds(); const bool low = c.getHeight() < 60; box = c.removeFromLeft (std::min (76, c.getHeight())); c.removeFromLeft (16); auto top = c.removeFromTop (28); choose.setBounds (top.removeFromLeft (choose.idealWidth() + 6)); c.removeFromTop (6); top.removeFromLeft (6); clear.setBounds ((low ? top : c.removeFromTop (26)).removeFromLeft (70));
}
void CoverPicker::paint (Graphics& g) { g.setColour (col::well); g.fillRect (box); if (image.isValid()) g.drawImage (image, box.toFloat(), juce::RectanglePlacement::fillDestination); else if (box.getWidth() > 60) { g.setFont (type()); g.setColour (col::faint); g.drawText ("No cover", box, Just::centred); } }

void paintDropZone (Graphics& g, juce::Rectangle<int> box, bool over, const String& title, const String& note)
{
    g.setColour (col::well); g.fillRect (box); const auto shape = mitre (box.toFloat().reduced (14), 26); g.setColour (over ? col::raised : col::base); g.fillPath (shape); { juce::Path dashes; const float gaps[] { 9, 7 }; juce::PathStrokeType (1.6f).createDashedStroke (dashes, shape, gaps, 2); g.setColour (over ? col::brass : col::frame); g.fillPath (dashes); }
    const auto mid = box.toFloat().getCentre(); const bool roomy = box.getHeight() > 170; if (roomy) drawMark (g, { mid.x, mid.y - 34 }, 28); const int y = (int) mid.y + (roomy ? 10 : -22); g.setColour (col::skin); g.setFont (type (17, semibold)); g.drawText (title, box.withY (y).withHeight (24), Just::centred); g.setColour (col::dim); g.setFont (type()); g.drawText (note, box.withY (y + 24).withHeight (20), Just::centred);
}

/* ---------- files that are already there ---------- */
Existing::Existing() { for (auto [b, a] : { std::pair { &replaceOld, replace }, { &keepBoth, rename }, { &skipOld, skip } }) { addAndMakeVisible (b); b->onClick = [this, a = a] { if (onAnswer) onAnswer (a); }; } replaceOld.setTooltip ("Write over the files that are there"); keepBoth.setTooltip ("Keep the files that are there, and give the new ones a number"); skipOld.setTooltip ("Write only what is not there yet"); }
int Existing::idealWidth() const { int w = 0; for (auto* b : { &replaceOld, &keepBoth, &skipOld }) w += b->idealWidth() + 8; return w; }
void Existing::resized() { auto r = getLocalBounds(); for (auto* b : { &skipOld, &keepBoth, &replaceOld }) b->setBounds (r.removeFromRight (b->idealWidth() + 8).withSizeKeepingCentre (b->idealWidth() + 4, 26)); }
std::vector<Target> Existing::look (const std::vector<File>& files) { std::vector<Target> r; for (auto& f : files) r.push_back ({ f, f.existsAsFile() }); return r; }
bool Existing::more (const std::vector<Target>& t) { return std::any_of (t.begin(), t.end(), [] (auto& x) { return ! x.replace && x.file.existsAsFile(); }); }
String Existing::question (const std::vector<Target>& files)
{
    juce::StringArray there; for (auto& f : files) if (f.replace) there.add (f.file.getFileName()); if (there.isEmpty()) return {}; const int n = there.size(), all = (int) files.size(); if (n > 3) { there.removeRange (3, n); there.add ("..."); }
    return (all == 1 ? String ("This file is") : String (n) + " of " + String (all) + (n == 1 ? " files is" : " files are")) + " already in the folder: " + there.joinIntoString (", ");
}
File Existing::freeName (const File& f, const std::function<bool (const File&)>& taken) { auto x = f; for (int k = 2; taken (x); ++k) x = f.getSiblingFile (f.getFileNameWithoutExtension() + " (" + String (k) + ")" + f.getFileExtension()); return x; }
std::vector<Target> Existing::answered (std::vector<Target> files, Answer how, const std::function<bool (const File&)>& taken)
{
    if (how == replace) return files; for (size_t i = 0; i < files.size(); ++i)
    {
        auto& f = files[i]; const auto before = files.begin() + (std::ptrdiff_t) i; const auto name = f.file; if (how == skip) { if (f.replace || f.file.existsAsFile()) f.file = File(); } else f.file = freeName (name, [&] (const File& x) { return x.exists() || std::any_of (files.begin(), before, [&] (auto& y) { return y.file == x; }) || (x != name && taken && taken (x)); }); f.replace = false;
    } return files;
}
} // namespace yosegi
