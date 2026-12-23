// SPDX-License-Identifier: GPL-3.0-or-later
// REF-A (test-only reference renderer) JUCE configuration. Adapted from the
// headless configuration of sloppy-synth (https://github.com/nfsp-ta/sloppy-synth,
// engine/juce_config/AppConfig.h at 4ad82b2, GPL-3.0-or-later), with juce_dsp removed
// so that Vital's fourier_transform.h selects the same FFT branch as the
// compatibility engine (KISS on Linux), as the specification requires for REF-A.
// Never shipped; never linked into any compatibility-engine target.
#pragma once

#ifndef JUCE_DISPLAY_SPLASH_SCREEN
 #define JUCE_DISPLAY_SPLASH_SCREEN 0
#endif

#define JUCE_MODULE_AVAILABLE_juce_audio_basics  1
#define JUCE_MODULE_AVAILABLE_juce_audio_formats 1
#define JUCE_MODULE_AVAILABLE_juce_core          1
#define JUCE_MODULE_AVAILABLE_juce_data_structures 1
#define JUCE_MODULE_AVAILABLE_juce_events        1
// juce_dsp deliberately absent (FFT parity). juce_audio_devices absent (no hardware).

#define JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED 1
#define JUCE_USE_CURL 0
#define JUCE_WEB_BROWSER 0
#define JUCE_LOAD_CURL_SYMBOLS_LAZILY 0
#define JUCE_USE_FLAC 0
#define JUCE_USE_OGGVORBIS 0
#define JUCE_USE_MP3AUDIOFORMAT 0
#define JUCE_USE_LAME_AUDIO_FORMAT 0
#define JUCE_USE_WINDOWS_MEDIA_FORMAT 0
#ifndef JUCE_STANDALONE_APPLICATION
 #define JUCE_STANDALONE_APPLICATION 1
#endif
