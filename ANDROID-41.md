# SonoBus Studio 41 for Android

Build 41 is an ARM64 test build based on Android build 40 at 99c8e6056a3096985137ee0df9322ef4722493c0. Its version name is `1.7.2-studio.41` and version code is 87.

| Build | Application ID | Installation |
| --- | --- | --- |
| GitHub Actions | `com.sonosaurus.sonobus.studio` | Uses the original Studio ID. A different test signing key can prevent installing over a previous build. |
| Local build with `-PsideBySide=true` | `com.sonosaurus.sonobus.studio.video` | Installs alongside build 40 and keeps separate settings. |

Use the side-by-side build to keep build 40 installed. Run one version at a time.

## Connect with Windows

1. Use the Windows Studio Video build. Join the same SonoBus audio group on both devices.
2. Open the camera button. On one device select **New room**, tap **Create room** and then **Copy link**. Send that link privately. On the other device select **VDO.Ninja link**, paste it and tap **Join**.
3. Alternatively select **SonoBus group** and **Join** on both devices. Anyone who knows the derived video room name can join. The SonoBus group password does not protect that video room.
4. Select a camera or tap **Choose screen**. Grant the requested permission, check the preview, then tap **Go live** for each source you want to send. Receiving video requires no local preview. Tap a tile to enlarge it. **Hide inputs** makes more viewing space.
5. Stop the camera and screen independently. **Leave** ends all video and keeps the SonoBus audio connection. **Back** closes video. The Android capture notification also has **Stop sharing** for the screen.

## Audio and screen capture

VDO.Ninja handles video over the internet. All video elements are muted and the SDK publishes only video tracks. SonoBus carries your microphone and any optional playback audio.

Use an up-to-date Android System WebView. Screen sharing and Phone Audio require Android 10 or newer. Android decides which screen or app options appear. With entire-screen sharing, other people can see notifications and anything else on that screen. Protected content may appear blank.

Stop an existing Phone Audio session before starting a screen preview. Adjust gain, FX and routing in Input Mixer before opening video. In **Phone Audio**, choose an eligible app or the wider mix, then enable **Send with screen**. The sound source is independent of the screen selection. It starts when the screen goes live. Some apps disallow playback capture. Use **Pause mixer send** to keep sharing the screen without sending its audio. Stopping that screen ends the attached audio capture. Android microphone permission is needed for playback capture.

Camera resolution and frame rate requests apply to the next preview. Screen capture uses a maximum long edge of 1280 pixels at up to 15 fps, or 854 pixels at the 480p setting. Actual performance depends on the phone and network.

## Build from source

Use a short directory path, JDK 17, Android platform 33, build tools 33.0.2, NDK 22.0.7026061 and CMake 3.22.1. In a Bash shell, set ANDROID_HOME to the SDK and run the following commands from the repository root.

```sh
cd mobile/Builds/Android
bash fixup.sh
printf 'sdk.dir=%s\n' "$ANDROID_HOME" > local.properties
bash gradlew -PsideBySide=true assembleRelease
```

On Windows use a forward-slash SDK path in local.properties and run gradlew.bat with the same arguments after fixup. The resulting APK is under app/build/outputs/apk/release_/release/. The optimized test build uses the local Android debug signer. Signing keys are not included. The default CI variant omits the sideBySide option and uses the original Studio application ID.

## Validation

The native and Java release build, signature, ZIP alignment and bundled assets were checked. A local WebView2 test used synthetic camera and screen inputs, local signaling and the Windows VDO.Ninja client code. Both outgoing videos decoded and a return stream rendered. Physical Android capture, permission dialogs, background operation, Phone Audio and a live internet call still need device testing.
