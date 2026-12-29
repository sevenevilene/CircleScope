#include "Recipe.h"
#include "PluginProcessor.h"
#include "ScopeComponent.h"

namespace recipe
{
namespace
{
    constexpr int version = 1;

    const juce::String thumbnailName { "thumbnail.png" };
    constexpr int thumbnailWaitMs = 1000;   // for the scope's next frame, before saving without

    juce::String partFileName (size_t index) { return "part " + juce::String ((int) index + 1) + ".wav"; }

    // A STATE tree for an instance known only by its source (one summed
    // with the instance saved from, which may be another plugin's): its
    // parameters as the plugin keeps them, and what it draws by hand.
    juce::ValueTree stateOf (const ScopeSource& source, const juce::Uuid& id)
    {
        juce::ValueTree state ("STATE");
        for (int i = 0; i < scope::numParams; ++i)
            state.appendChild (juce::ValueTree ("PARAM", { { "id", scope::paramTable[i].id }, { "value", source.get (i) } }), nullptr);
        state.setProperty ("instanceId", id.toString(), nullptr);
        state.setProperty ("sumWith", juce::String(), nullptr);

        auto list = [] (const std::atomic<float>* values, int count)
        {
            juce::StringArray texts;
            for (int i = 0; i < count; ++i)
                texts.add (juce::String (values[i].load(), 4));
            return texts.joinIntoString (",");
        };
        state.setProperty ("fieldCurve", list (source.fieldCurve, scope::fieldCurvePoints), nullptr);
        state.setProperty ("fadeCurve", list (source.fadeCurve, scope::fieldCurvePoints), nullptr);
        state.setProperty ("showCurve", list (source.showCurve, scope::fieldCurvePoints), nullptr);
        state.setProperty ("sliceNudge", list (source.sliceNudge, ScopeSource::maxSliceNudges), nullptr);
        state.setProperty ("sliceThickness", list (source.sliceThickness, ScopeSource::maxSliceNudges), nullptr);
        state.setProperty ("sliceLayers", CircleScopeProcessor::sliceLayersToText (source), nullptr);
        return state;
    }

    Part partOf (const ScopeSource& source, juce::ValueTree state)
    {
        Part part;
        part.state = std::move (state);
        part.sampleRate = source.sampleRate.load();
        part.mono = source.mono.load();
        part.fixedGain = source.fixedGain.load();
        part.audio.setSize (2, samples);
        part.audio.clear();
        return part;
    }
}

// The sound is read as the analyser reads it (CurveAnalyser::readSamples):
// the instance's newest, or the moment it is scrubbed to, and the others'
// from the same moment on the clock they share, or as far before their
// newest as that.
Recipe capture (CircleScopeProcessor& processor)
{
    Recipe made;

    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    const auto ownState = [&saved]
    {
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize()))
            return juce::ValueTree::fromXml (*xml);
        return juce::ValueTree ("STATE");
    }();

    std::vector<std::shared_ptr<const ScopeSource>> sources { processor.sourceHolder };
    made.parts.push_back (partOf (processor.source, ownState));

    const auto entries = InstanceRegistry::get().list();
    for (auto& partner : processor.getPartners())
    {
        if (partner == nullptr || partner.get() == &processor.source)
            continue;
        juce::Uuid id;
        for (const auto& e : entries)
            if (e.source.get() == partner.get())
                id = e.id;
        made.parts.push_back (partOf (*partner, stateOf (*partner, id)));
        sources.push_back (std::move (partner));
    }

    constexpr juce::int64 furthestBack = (juce::int64) ScopeSource::ringSize - samples - 4096;
    const auto count = sources.size();
    std::vector<juce::int64> offset (count), written (count);
    juce::int64 common = std::numeric_limits<juce::int64>::max();
    bool locked = count > 1;
    for (size_t k = 0; k < count; ++k)
    {
        const auto& src = *sources[k];
        const int domain = src.clockDomain.load();
        locked = locked && domain != 0 && domain == sources[0]->clockDomain.load()
                 && juce::exactlyEqual (src.sampleRate.load(), sources[0]->sampleRate.load());
        offset[k] = src.clockOffset.load();
        written[k] = (juce::int64) src.rings[1].getWritePosition();
        common = juce::jmin (common, written[k] + offset[k]);
    }

    const auto scrubTo = (juce::int64) sources[0]->scrubTo.load();
    const auto lag = scrubTo >= 0 ? juce::jlimit ((juce::int64) 0, furthestBack, written[0] - scrubTo) : (juce::int64) 0;
    common -= lag;
    for (size_t k = 0; k < count && locked; ++k)
        locked = written[k] + offset[k] - common <= furthestBack;

    for (size_t k = 0; k < count; ++k)
    {
        const auto end = locked ? common - offset[k] : written[k] - lag;
        const int have = (int) juce::jlimit ((juce::int64) 0, (juce::int64) samples, end);   // a ring that has not been filled yet
        for (int ch = 0; ch < 2; ++ch)
            sources[k]->rings[ch].read ((size_t) (end - have), made.parts[k].audio.getWritePointer (ch, samples - have), have);
    }

    const auto& colours = scope::SceneColours::get();
    made.colourScale = colours.read().toString();
    made.colourScaleChanged = colours.getStamp();
    return made;
}

bool write (const Recipe& recipe, const juce::File& file)
{
    juce::ValueTree root ("CircleScopeRecipe");
    root.setProperty ("version", version, nullptr);
    root.setProperty ("samples", samples, nullptr);
    root.setProperty ("colourScale", recipe.colourScale, nullptr);
    root.setProperty ("colourScaleChanged", juce::String (recipe.colourScaleChanged), nullptr);

    juce::ZipFile::Builder zip;
    for (size_t i = 0; i < recipe.parts.size(); ++i)
    {
        const auto& part = recipe.parts[i];
        juce::ValueTree node ("Part");
        node.setProperty ("audio", partFileName (i), nullptr);
        node.setProperty ("sampleRate", part.sampleRate, nullptr);
        node.setProperty ("mono", part.mono, nullptr);
        node.setProperty ("fixedGain", part.fixedGain, nullptr);
        node.appendChild (part.state.createCopy(), nullptr);
        root.appendChild (node, nullptr);

        juce::MemoryBlock wav;
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (wav, false);
            juce::WavAudioFormat format;
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                              .withSampleRate (part.sampleRate)
                                                              .withNumChannels (2)
                                                              .withBitsPerSample (32)
                                                              .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (part.audio, 0, part.audio.getNumSamples()))
                return false;
        }   // the writer finishes the file as it goes
        auto bytes = std::make_unique<juce::MemoryInputStream> (wav, true);
        zip.addEntry (bytes.release(), 6, partFileName (i), juce::Time::getCurrentTime());
    }

    if (recipe.thumbnail.isValid())
    {
        juce::MemoryOutputStream png;
        if (juce::PNGImageFormat().writeImageToStream (recipe.thumbnail, png))
        {
            // Stored, not deflated: a PNG is compressed already, and Quick Look reads it straight out.
            const auto block = png.getMemoryBlock();
            zip.addEntry (new juce::MemoryInputStream (block, true), 0, thumbnailName, juce::Time::getCurrentTime());
        }
    }

    const auto xml = root.toXmlString();
    zip.addEntry (new juce::MemoryInputStream (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 6, "recipe.xml", juce::Time::getCurrentTime());

    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! zip.writeToStream (out, nullptr))
            return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

void save (CircleScopeProcessor& processor, ScopeComponent* scope, const juce::File& file, std::function<void (bool, int)> onSaved)
{
    struct Saving
    {
        Recipe recipe;
        bool started = false;   // message thread
    };
    auto saving = std::make_shared<Saving>();
    saving->recipe = capture (processor);

    // With the thumbnail, or without it once the scope has had long enough.
    auto finish = [saving, file, done = std::move (onSaved)] (const juce::Image& thumbnail)
    {
        if (std::exchange (saving->started, true))
            return;
        saving->recipe.thumbnail = thumbnail;
        juce::Thread::launch ([saving, file, done]
        {
            const bool saved = recipe::write (saving->recipe, file);
            const int parts = (int) saving->recipe.parts.size();
            juce::MessageManager::callAsync ([done, saved, parts] { if (done) done (saved, parts); });
        });
    };

    if (scope == nullptr)
        return finish ({});
    scope->takeThumbnail (finish);
    juce::Timer::callAfterDelay (thumbnailWaitMs, [finish] { finish ({}); });
}

std::optional<Recipe> read (const juce::File& file, juce::String& error)
{
    juce::ZipFile zip (file);
    auto text = [&zip] (const juce::String& name) -> std::unique_ptr<juce::InputStream>
    {
        if (const auto* entry = zip.getEntry (name))
            return std::unique_ptr<juce::InputStream> (zip.createStreamForEntry (*entry));
        return nullptr;
    };

    auto xmlStream = text ("recipe.xml");
    if (xmlStream == nullptr)
    {
        error = "This is not a CircleScope recipe: it has no recipe.xml";
        return std::nullopt;
    }
    const auto root = juce::ValueTree::fromXml (xmlStream->readEntireStreamAsString());
    if (! root.hasType ("CircleScopeRecipe"))
    {
        error = "This is not a CircleScope recipe";
        return std::nullopt;
    }
    if ((int) root["version"] > version)
    {
        error = "This recipe was made by a newer CircleScope";
        return std::nullopt;
    }

    Recipe recipe;
    recipe.colourScale = root["colourScale"].toString();
    if (auto png = text (thumbnailName))
        recipe.thumbnail = juce::PNGImageFormat().decodeImage (*png);
    recipe.colourScaleChanged = root["colourScaleChanged"].toString().getLargeIntValue();

    juce::WavAudioFormat format;
    for (const auto& node : root)
    {
        if (! node.hasType ("Part"))
            continue;

        Part part;
        part.state = node.getChildWithName ("STATE").createCopy();
        part.sampleRate = juce::jlimit (8000.0, 768000.0, (double) node.getProperty ("sampleRate", 48000.0));
        part.mono = node["mono"];
        part.fixedGain = (float) node["fixedGain"];
        part.audio.setSize (2, samples);
        part.audio.clear();

        if (auto stream = text (node["audio"].toString()))
            if (std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (stream.release(), true)); reader != nullptr)
            {
                // The newest samples are the moment shown: keep the end.
                const auto length = (int) juce::jmin ((juce::int64) samples, reader->lengthInSamples);
                reader->read (&part.audio, samples - length, length, reader->lengthInSamples - length, true, true);
            }

        if (part.state.isValid())
            recipe.parts.push_back (std::move (part));
    }

    if (recipe.parts.empty())
    {
        error = "This recipe has no instances in it";
        return std::nullopt;
    }
    return recipe;
}

void apply (CircleScopeProcessor& processor, const Part& part, int clockDomain)
{
    if (auto xml = part.state.createXml())
    {
        juce::MemoryBlock data;
        juce::AudioProcessor::copyXmlToBinary (*xml, data);
        processor.setStateInformation (data.getData(), (int) data.getSize());
    }

    auto& source = processor.source;
    source.sampleRate.store (part.sampleRate);
    source.mono.store (part.mono);
    source.fixedGain.store (part.fixedGain);
    source.scrubTo.store (-1);

    // The part's sound, as the newest on the rings. Every part of a recipe
    // has as many samples, so on a clock at the same place in all of them
    // they line up as they did.
    for (int ch = 0; ch < 2; ++ch)
        source.rings[ch].push (part.audio.getReadPointer (juce::jmin (ch, part.audio.getNumChannels() - 1)), part.audio.getNumSamples());
    source.clockOffset.store (-(juce::int64) source.rings[1].getWritePosition());
    source.clockDomain.store (clockDomain);
}
}
