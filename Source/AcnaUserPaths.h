/*
    AcnaUserPaths.h
    ACNA Audio shared user-data locations.

    Every ACNA plug-in stores user files under:
        <Documents>/ACNA Audio/<PRODUCT>/
    where <Documents> is the operating system's Documents folder. Never hardcode
    a drive letter or user name; juce::File::userDocumentsDirectory resolves the
    correct location on every machine and platform.
*/
#pragma once

#include <juce_core/juce_core.h>

namespace acna::userpaths
{
    inline constexpr const char* kCompanyFolder = "ACNA Audio";

    /** <Documents>/ACNA Audio */
    inline juce::File documentsRoot()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                   .getChildFile (kCompanyFolder);
    }

    /** <Documents>/ACNA Audio/<PRODUCT>, created on demand. */
    inline juce::File productRoot (const juce::String& product)
    {
        auto dir = documentsRoot().getChildFile (product);
        dir.createDirectory();
        return dir;
    }

    /** <Documents>/ACNA Audio/<PRODUCT>/<subfolder>, created on demand. */
    inline juce::File folder (const juce::String& product, const juce::String& subfolder)
    {
        auto dir = productRoot (product).getChildFile (subfolder);
        dir.createDirectory();
        return dir;
    }

    inline juce::File presets    (const juce::String& product) { return folder (product, "Presets"); }
    inline juce::File patches    (const juce::String& product) { return folder (product, "Patches"); }
    inline juce::File exports    (const juce::String& product) { return folder (product, "Exports"); }
    inline juce::File renders    (const juce::String& product) { return folder (product, "Renders"); }
    inline juce::File recordings (const juce::String& product) { return folder (product, "Recordings"); }
}

