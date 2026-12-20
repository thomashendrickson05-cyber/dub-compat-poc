// SPDX-License-Identifier: GPL-3.0-or-later
// REF-A test-only JUCE umbrella header (adapted from sloppy-synth 4ad82b2,
// GPL-3.0-or-later). ProjectInfo reports Vital 1.0.6, the version the
// compatibility engine targets, so LoadSave's version checks behave as in 1.0.6.
#pragma once

#include "AppConfig.h"

// Upstream fourier_transform.h includes kissfft/kissfft.h inside namespace vital on
// the non-vDSP, non-juce_dsp branch; it compiles only if kissfft's standard headers
// were already included. Upstream Linux builds always had juce_dsp, so this branch
// was never built there. Including them here changes no upstream code or arithmetic.
#include <complex>
#include <utility>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#if ! DONT_SET_USING_JUCE_NAMESPACE
 using namespace juce;
#endif

#if ! JUCE_DONT_DECLARE_PROJECTINFO
namespace ProjectInfo {
  const char* const projectName = "ref-render";
  const char* const companyName = "compat-engine-tests";
  const char* const versionString = "1.0.6";
  const int versionNumber = 0x10006;
}
#endif
