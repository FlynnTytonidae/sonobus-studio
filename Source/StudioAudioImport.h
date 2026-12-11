// SPDX-License-Identifier: GPLv3-or-later WITH Appstore-exception
#pragma once
#include "JuceHeader.h"

#if JUCE_ANDROID
namespace StudioAudioImport
{
    // Android document providers may return a non-seekable stream or an
    // incorrect/unknown stream length. Decoders need a reliable random-access
    // stream. Keep a temporary compressed copy, not an expanded PCM/WAV file.
    class TemporaryInputStream final : public juce::InputStream
    {
    public:
        TemporaryInputStream (std::unique_ptr<juce::TemporaryFile> f,
                              std::unique_ptr<juce::FileInputStream> s)
            : temp (std::move (f)), stream (std::move (s)) {}

        juce::int64 getTotalLength() override { return stream->getTotalLength(); }
        juce::int64 getPosition() override { return stream->getPosition(); }
        bool setPosition (juce::int64 pos) override { return stream->setPosition (pos); }
        bool isExhausted() override { return stream->isExhausted(); }
        int read (void* dest, int count) override { return stream->read (dest, count); }

    private:
        // Members are destroyed in reverse order: close the stream first.
        std::unique_ptr<juce::TemporaryFile> temp;
        std::unique_ptr<juce::FileInputStream> stream;
    };

    inline std::unique_ptr<juce::InputStream> openSeekable (const juce::URL& url)
    {
        if (url.isEmpty()) return {};
        if (url.isLocalFile())
            return url.getLocalFile().createInputStream();

        auto doc = juce::AndroidDocument::fromDocument (url);
        auto input = doc.hasValue() ? doc.createInputStream()
                                    : std::unique_ptr<juce::InputStream>{};
        if (input == nullptr)
            input = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
        if (input == nullptr) return {};

        auto temp = std::make_unique<juce::TemporaryFile> (juce::String (".audio"));
        {
            auto output = temp->getFile().createOutputStream();
            if (output == nullptr || !output->openedOk()) return {};
            const auto expected = input->getTotalLength();
            juce::int64 written = 0;
            juce::HeapBlock<char> buffer (65536);
            for (;;)
            {
                const int count = input->read (buffer.getData(), 65536);
                if (count <= 0) break;
                if (!output->write (buffer.getData(), (size_t) count)) return {};
                written += count;
            }
            output->flush();
            if (output->getStatus().failed() || written == 0 ||
                (expected > 0 && written != expected)) return {};
        }
        auto local = temp->getFile().createInputStream();
        if (local == nullptr || !local->openedOk()) return {};
        return std::make_unique<TemporaryInputStream> (std::move (temp), std::move (local));
    }

    inline juce::AudioFormatReader* createReader (juce::AudioFormatManager& manager,
                                                 const juce::URL& url)
    {
        if (url.isEmpty()) return nullptr;
        // File-based lookup preserves the normal WAV/FLAC path for local files.
        if (url.isLocalFile())
            if (auto* reader = manager.createReaderFor (url.getLocalFile()))
                return reader;

        return manager.createReaderFor (openSeekable (url));
    }

    inline juce::String displayName (const juce::URL& url)
    {
        if (url.isLocalFile()) return url.getLocalFile().getFileNameWithoutExtension();
        auto doc = juce::AndroidDocument::fromDocument (url);
        auto name = doc.hasValue() ? doc.getInfo().getName() : juce::String();
        if (name.isEmpty()) name = juce::URL::removeEscapeChars (url.getFileName());
        return name.containsChar ('.') ? name.upToLastOccurrenceOf (".", false, false) : name;
    }
}
#endif
