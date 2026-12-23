/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

// dub-compat-poc patch 0005-unity-common-without-application: removed border_bounds_constrainer.cpp (GUI)

#include "line_generator.cpp"
// dub-compat-poc patch 0005: removed midi_manager.cpp (application MIDI handling; allocates on the audio thread)
// The engine headers midi_manager.cpp included are kept, so later files in this unit see
// the same declarations as upstream (synth_strings.h needs vital::StereoEncoder).
#include "sound_engine.h"
#include "synth_types.h"
#include "load_save.h"
#include "tuning.cpp"
// dub-compat-poc patch 0005: removed startup.cpp (config files, install checks)
// dub-compat-poc patch 0005: removed synth_gui_interface.cpp (GUI)
#include "synth_parameters.cpp"
#include "load_save.cpp"
#include "synth_types.cpp"
// dub-compat-poc patch 0005: removed synth_base.cpp (application engine wrapper)
#include "wavetable_component_factory.cpp"
#include "wavetable_keyframe.cpp"
#include "file_source.cpp"
#include "shepard_tone_source.cpp"
#include "frequency_filter_modifier.cpp"
#include "wave_fold_modifier.cpp"
#include "phase_modifier.cpp"
#include "wavetable_creator.cpp"
#include "wave_line_source.cpp"
#include "wave_source.cpp"
#include "wavetable_group.cpp"
#include "wave_window_modifier.cpp"
#include "wavetable_component.cpp"
#include "pitch_detector.cpp"
#include "wave_warp_modifier.cpp"
#include "slew_limit_modifier.cpp"
