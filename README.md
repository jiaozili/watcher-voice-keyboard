# Watcher Voice Keyboard

Turn speech into editable text on a Windows PC using a SenseCAP Watcher W1-A. Dictate directly, polish a sentence in its original language or translate between Chinese and English. The helper inserts the result once and leaves sending it to you.

## Use the keyboard

1. Connect the bottom USB-C port to the computer with a data cable. Use a Watcher configured for the CodeCraft speech service and an internet-connected 2.4 GHz Wi-Fi network.
2. Start the Windows helper. Wait for the check mark on Watcher and click a text field in an ordinary, non-elevated editor such as Notepad.
3. Tap **Dictate**, **Polish** or **Translate**. You can also turn the wheel to move one position, pause briefly and turn again. The ends stop at the first and last options.
4. Hold the wheel while speaking and release it to insert the result. For hands-free recording, tap **Record** and then **Done**. Tap **Cancel** before insertion to discard the result.
5. Check the text before sending. Tap **中** or **EN** to switch the interface language. Translation direction follows the language spoken.

To type wirelessly, pair over USB first. Keep both devices on the same private local network, tap the connection label, choose **Wi-Fi** and wait for the check mark before unplugging USB. Keep Watcher powered. For a new network, connect USB and choose **Set up Watcher Wi-Fi** from the tray menu.

## Build the Windows helper

Use Windows x64 with .NET Framework 4.8 and PowerShell. Run these commands from the repository root. The standalone executable and the optional per-user installer are separate builds.

```powershell
./windows/build.ps1
./windows/package.ps1 -Compiler 'C:\path\to\Bin\makensis.exe'
```

The first command creates `WatcherVoiceV211.exe`. The second requires Unicode NSIS 3 with English and Simplified Chinese resources. It produces an unsigned installer for version 2.1.1. Installing can enable automatic startup at sign-in. Use the tray menu to change that setting or quit.

## Build the Watcher firmware

The source tree contains a native ESP-IDF application, its board support package and the shared components it uses. Firmware 2.1.2 targets ESP32-S3 on the 32 MB Watcher W1-A. Start in an activated ESP-IDF 6.0.2 shell. Use a short ASCII path on Windows and allow the component manager to fetch the locked dependencies.

```powershell
Set-Location esp32/devices/sensecap-watcher/targets/examples/mic_level
idf.py -D IDF_TARGET=esp32s3 build
```

Review `watcher.csv` and the generated flash arguments against the actual device. Back up the device before writing. An application-only binary is different from a merged factory image. Flashing can replace the current app and clear settings.

Provision the network and CodeCraft Dev Kit through the Hub firmware setup or a compatible CodeCraft serial configuration client. The [parameter schema](esp32/devices/sensecap-watcher/targets/examples/mic_level/app-config.json) contains field declarations only. Personal configuration, pairing records and service credentials stay outside this repository. Close the browser serial connection before starting the Windows helper.

## Check your changes

Run the host checks from the repository root with Python 3 and GCC on PATH. The protocol check also needs the dependencies downloaded during the native build. Use a writable ASCII temporary directory.

```powershell
python tests/gestures.py $env:TEMP
python tests/protocol.py esp32/devices/sensecap-watcher/targets/examples/mic_level/managed_components "$env:TEMP/voice-frames.txt"
./windows/build.ps1 -Test -Output "$env:TEMP/WatcherTests.exe"
& "$env:TEMP/WatcherTests.exe"
```

The committed display labels are ready to build. Regenerating them with `tools/make_labels.py` requires Pillow and locally installed Microsoft YaHei and Segoe UI fonts on Windows. No font files are distributed.

## Data and limitations

- Both connection modes need internet access. CodeCraft processes the audio for speech recognition. Polish and Translate also send the final transcript for text processing. Check your device allowance and avoid dictating confidential information.
- One recording lasts up to 60 seconds. Cancellation stops insertion. It cannot recall audio already sent. If insertion is uncertain, inspect the original field before retrying.
- USB and paired Wi-Fi carry the text to the Windows helper. It uses Windows Unicode input. Terminal windows, elevated programs and some custom controls may reject input. Keep the intended field focused.
- If editing fails, choose **Use original** or **Discard**. The helper does not automatically submit messages.

## Source and licensing

Original Watcher Voice Keyboard code is available under the [MIT License](LICENSE). Existing third-party files keep their own terms, including the [CodeCraft Apache license](esp32/LICENSE), [notices](esp32/NOTICE) and the [touch driver license](esp32/platforms/esp-idf/components/esp_lcd_touch_spd2010/license.txt). See [THIRD_PARTY.md](THIRD_PARTY.md) for attribution and scope.
