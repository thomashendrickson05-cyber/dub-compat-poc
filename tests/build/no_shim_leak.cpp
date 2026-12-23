// SPDX-License-Identifier: AGPL-3.0-only
//
// Compile-time proof that linking libvcompat_upstream does NOT put the JUCE shim
// or the upstream headers on a consumer's include path. This target links only
// vcompat_upstream (exactly as a JUCE 8 plug-in target would). If compat/shim or
// the upstream directories leaked through CMake usage requirements, the
// __has_include checks below would fire and the build would fail.
#if defined(__has_include)
#  if __has_include("JuceHeader.h") || __has_include(<JuceHeader.h>)
#    error "compat/shim/JuceHeader.h leaked onto a consumer's include path"
#  endif
#  if __has_include("sound_engine.h") || __has_include("fourier_transform.h")
#    error "upstream include directories leaked onto a consumer's include path"
#  endif
#else
#  error "__has_include is required for this check"
#endif

int main() { return 0; }
