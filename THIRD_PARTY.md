# Third-party notices

The MIT license at the root applies to original contributions to Watcher Voice Keyboard. Existing copyright statements, SPDX headers, third-party notices and component licenses continue to apply.

## CodeCraft and ESP-IDF

- The firmware uses the SenseCAP Watcher target from [CodeCraft AI Hardware 0.5.2](https://github.com/Seeed-Solution/codecraft-ai-hardware/tree/024c21b3b64b7c3fa57e59b1875f86a6d3550835). See [Apache 2.0](esp32/LICENSE) and the [upstream notices](esp32/NOTICE). The upstream notice also lists components outside this source distribution.
- The exported mic_level example was adapted from the Watcher ASR example. Adaptations include recording controls, wireless pairing, status feedback, text processing and Windows delivery. Application configuration and the build profile were adjusted for this firmware. The configuration descriptor uses LF line endings. Files bearing Apache-2.0 headers retain that license.
- The local SPD2010 touch component includes its [own license](esp32/platforms/esp-idf/components/esp_lcd_touch_spd2010/license.txt). ESP-IDF and the managed dependencies are obtained separately under their respective licenses.

## Other tools

Windows, .NET Framework, NSIS, the installed typefaces, Pillow, Python and the build toolchain are external prerequisites. No rights to those products or the CodeCraft service are granted by the project license.
