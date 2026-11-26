<h1 align="center">Beat This! Vamp Plugin Manual</h1>

<p align="center">
<i>Version APPVERSION for Windows, Mac & Linux</i><br>
<i>Manual by Pierre Guillot</i><br>
<a href="https://www.ircam.fr">www.ircam.fr</a><br><br>
</p>

<p align="center">
<img src="../resource/Ircam-logo-noir-RS.png" alt="Example" width="200"/>
</p>

## Table of contents

1. [Introduction](#introduction)
2. [Requirements](#requirements)
3. [Installation](#installation)
4. [Outputs](#outputs)
5. [Analysis](#analysis)
6. [Model](#model)
7. [Use cases and limitations](#use-cases-and-limitations)
8. [Credits](#credits)

## Introduction

The Beat This! plugin is an implementation of the [Beat This!](https://github.com/CPJKU/beat_this) beat and downbeat tracking model, developed by the Institute of Computational Perception of the Johannes Kepler University Linz, as a [Vamp plugin](https://www.vamp-plugins.org/).

Beat This! is a transformer model that estimates, for each frame of the audio (50 frames per second), the probability of a beat and the probability of a downbeat (the first beat of a bar). Contrary to most beat trackers, the beats and the downbeats are obtained by a simple peak picking of these probabilities, without post-processing with a dynamic Bayesian network: the model does not assume a constant tempo nor a constant meter, hence the tempo and the meter can vary freely.

The Beat This! Vamp Plugin has been designed for use in the free audio analysis application [Partiels](https://forum.ircam.fr/projects/detail/partiels/).

## Requirements

- Windows 10
- MacOS 13.3 (ARM)
- Linux

## Installation

Use the installer for your operating system (on Linux, run the *Install.sh* script of the archive). The plugin bundle *ircambeatthis.vamp*, which contains the dynamic library, the category file and the model, will be installed in your operating system's Vamp plugin installation directory:
- Linux: `~/vamp`
- MacOS: `/Library/Audio/Plug-Ins/Vamp`
- Windows: `C:\Program Files\Vamp Plugins`

## Outputs

The plugin has a single output:

- **Beats**: the beats labelled with their bar and their position in the bar as *bar.beat* (*1.1* for the first downbeat, *1.2* for the following beat, etc.). The beats before the first downbeat (anacrusis) are numbered backward with the number of beats of the first complete bar, in the bar *0* then in the negative bars if the anacrusis is longer than a bar (for example, *-1.3 -1.4 0.1 0.2 0.3 0.4 1.1* with bars of four beats); their label is empty if the meter of the first bar is unknown (if the audio contains less than two downbeats). Each beat also has an extra output:
  - **Downbeat**: *1* if the beat is a downbeat (the first beat of a bar), *0* otherwise.

  In Partiels, the downbeats can be displayed exclusively by filtering the beats with the *Downbeat* extra output.

## Analysis

The model analyzes the audio at 22050 Hz (the audio stream is resampled) and mono (the plugin only accepts one channel, the host mixes the channels). The plugin has no parameter.

The audio stream is analyzed by chunks of 30 seconds (1500 frames) that overlap slightly, as the reference implementation of the model does: the beats are generated progressively, with a latency of about 30 seconds, and the memory used by the analysis does not depend on the duration of the audio stream. The result is exactly the same as the analysis of the whole audio stream at once.

## Model

The plugin uses the *final0* checkpoint of Beat This! (trained on all the datasets of the paper except GTZAN) converted to the GGUF format by the [CrispASR](https://huggingface.co/cstr/beat-this-GGUF) project, with its weights stored as 16-bit floating-point numbers (the difference with the 32-bit floating-point weights is negligible). It is embedded in the Resources folder of the plugin bundle.

## Use cases and limitations

The model is trained on a large variety of musical genres (pop, rock, jazz, classical, electronic, world music, etc.), including music without percussion. The downbeats are estimated independently of the beats and are aligned on the nearest beat, hence the meter can change from one bar to another, but a missed downbeat merges two bars. As the model does not regularize the beats, the result can contain irregular beats in the passages where the pulse is ambiguous (rubato, silences, transitions), and the tracked pulse can jump to its double or half. On audio without musical pulse (speech, sound scenes), the model generates few or no beats.

## Credits

- **[Beat This! Vamp plugin](https://www.ircam.fr/)** by Pierre Guillot at IRCAM
- **[Beat This!](https://github.com/CPJKU/beat_this)** model by Francesco Foscarin, Jan Schlüter and Gerhard Widmer, Institute of Computational Perception, JKU Linz (*Beat This! Accurate Beat Tracking Without DBN Postprocessing*, ISMIR 2024)
- **[CrispASR](https://github.com/CrispStrobe/CrispASR)** for the implementation of Beat This! with [ggml](https://github.com/ggml-org/ggml) and the conversion of the model
- **[Vamp](https://www.vamp-plugins.org)** by the Centre for Digital Music, Queen Mary, University of London

The Beat This! Vamp Plugin is distributed under the MIT License. The code and the weights of Beat This!, CrispASR and ggml are distributed under the MIT License, and the other third-party libraries under permissive licenses (MIT, BSD 3-Clause). The third-party notices and the full texts of the licenses are in the Resources/licenses folder of the plugin bundle.
