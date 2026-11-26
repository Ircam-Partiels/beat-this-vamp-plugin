# Beat This! Vamp Plugin

<p align="center">
    <a href="https://github.com/Ircam-Partiels/beat-this-vamp-plugin/actions/workflows/ci.yml"><img src="https://github.com/Ircam-Partiels/beat-this-vamp-plugin/actions/workflows/ci.yml/badge.svg" alt="Workflows"></a>
  </p>

The Beat This! plugin is an implementation of the [Beat This!](https://github.com/CPJKU/beat_this) beat and downbeat tracking model, developed by the Institute of Computational Perception of the Johannes Kepler University Linz, as a [Vamp plugin](https://www.vamp-plugins.org/). It generates the **beats** labelled with their bar and their position in the bar (*bar.beat*), with the **downbeat** as extra output (1 for the downbeats, 0 for the other beats).

The model does not use a post-processing with a dynamic Bayesian network, hence the tempo and the meter can vary freely. The audio stream is analyzed by chunks of 30 seconds, with exactly the same result as the analysis of the whole stream (the beats are generated with a latency of about 30 seconds and the memory does not depend on the duration of the audio).

The Beat This! model is embedded in the plugin (so you don't have to download anything to start experimenting).

The Beat This! Vamp Plugin has been designed for use in the free audio analysis application [Partiels](https://forum.ircam.fr/projects/detail/partiels/).

## Installation

Download the Beat This! Vamp plugin installation package for your operating system from the [Releases](https://github.com/Ircam-Partiels/beat-this-vamp-plugin/releases) section and run the installer.

## Use

Launch the Partiels application. In a new or existing document, create a new analysis track with the Beat This! plugin and select the Beats output (the downbeats can be displayed exclusively by filtering the beats with the Downbeat extra output). Please refer to the manual available in the [Releases](https://github.com/Ircam-Partiels/beat-this-vamp-plugin/releases) section for further information.

## Compilation

The compilation system is based on [CMake](https://cmake.org/), for example:
```
git submodule update --init --recursive
cmake . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest -C Release -VV --test-dir build
```

Only the implementation of Beat This! of [CrispASR](https://github.com/CrispStrobe/CrispASR) (and its ggml library) is compiled. The submodule is the `dev/beat-this-vamp` branch of the [Ircam-Partiels fork](https://github.com/Ircam-Partiels/CrispASR/tree/dev/beat-this-vamp) of CrispASR, which exposes one pass of the model so that the audio stream can be analyzed chunk by chunk (it should be proposed upstream).

## Credits

- **[Beat This! Vamp plugin](https://www.ircam.fr/)** by Pierre Guillot at IRCAM IMR Department
- **[Beat This!](https://github.com/CPJKU/beat_this)** model by Francesco Foscarin, Jan Schlüter and Gerhard Widmer, Institute of Computational Perception, JKU Linz
- **[CrispASR](https://github.com/CrispStrobe/CrispASR)** by CrispStrobe for the implementation of Beat This! with ggml
- **[Vamp SDK](https://github.com/vamp-plugins/vamp-plugin-sdk)** by Chris Cannam, copyright (c) 2005-2024 Chris Cannam and Centre for Digital Music, Queen Mary, University of London.
- **[Ircam Vamp Extension](https://github.com/Ircam-Partiels/ircam-vamp-extension)** by Pierre Guillot at [IRCAM IMR department](https://www.ircam.fr/).
- **[Laterbus](https://freemusicarchive.org/music/musical-meanderings/organic-ditties/laterbus/)** by [Musical Meanderings](https://freemusicarchive.org/music/musical-meanderings/) (album [Organic Ditties](https://freemusicarchive.org/music/musical-meanderings/organic-ditties), Free Music Archive), based on [Laterus](https://freemusicarchive.org/music/Blue_Dot_Sessions/the-bureau/laterus/) by Blue Dot Sessions, both licensed under [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), for the audio excerpt of the test document.

## License

The Beat This! Vamp Plugin is distributed under the [MIT License](LICENSE). It includes third-party software and models that remain under their own licenses:

| Component | License |
| --- | --- |
| [CrispASR](https://github.com/CrispStrobe/CrispASR) (implementation of Beat This! and loader of the GGUF models) | [MIT License](CrispASR/LICENSE) |
| [ggml](https://github.com/CrispStrobe/ggml) (included in CrispASR) | [MIT License](CrispASR/ggml/LICENSE) |
| [Vamp Plugin SDK](https://github.com/vamp-plugins/vamp-plugin-sdk) | MIT-style license (and BSD 3-Clause for KissFFT) |
| [Ircam Vamp Extension](https://github.com/Ircam-Partiels/ircam-vamp-extension) | [MIT License](ircam-vamp-extension/LICENSE) |
| [Beat This!](https://github.com/CPJKU/beat_this) model (final0 checkpoint) by CPJKU | [MIT License](resource/BeatThis-LICENSE.txt) |

The embedded model is the GGUF conversion of the [CrispASR](https://huggingface.co/cstr/beat-this-GGUF) project. The [third-party notices](resource/ThirdPartyNotices.txt) and the full texts of the licenses are copied into the `Resources/licenses` folder of the plugin bundle, hence they are distributed with the plugin and the installers.

The audio excerpt of the Partiels test document ([test/Musical Meanderings - Laterbus - Excerpt.wav](test/Musical%20Meanderings%20-%20Laterbus%20-%20Excerpt.wav)) is an excerpt of [Laterbus](https://freemusicarchive.org/music/musical-meanderings/organic-ditties/laterbus/) by [Musical Meanderings](https://freemusicarchive.org/music/musical-meanderings/), itself based on [Laterus](https://freemusicarchive.org/music/Blue_Dot_Sessions/the-bureau/laterus/) by Blue Dot Sessions, both licensed under the [Creative Commons Attribution-NonCommercial 4.0 International License](https://creativecommons.org/licenses/by-nc/4.0/). It is not covered by the MIT License and is not distributed with the plugin and the installers.
