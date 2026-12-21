# SonoBus Studio 42 for Android

Build 42 retains Android build 41's camera, screen sharing and Phone Audio functionality and adds automatic video room selection. Version name: `1.7.2-studio.42`, version code: 88.

- Join a SonoBus audio group, then open the camera button. **SonoBus group** is selected automatically and the matching VDO.Ninja link is populated. Tap the link icon to copy it before joining, or **Join** to receive video from that room.
- Joining video does not activate the camera, screen or Phone Audio. Preview a source and choose **Go live** to publish.
- A new SonoBus group uses its own corresponding video room when the video panel is reopened. Links use the same room-name derivation as build 41. The SonoBus group password does not protect the video room. Share the link privately.
- New room and manually pasted VDO.Ninja link remain available; selecting either is not overwritten by group updates. A manually pasted link is retained when leaving video.
- Install over the existing APK only when both APKs have the same application ID and signing certificate. The default CI build uses the Studio application ID; a locally signed side-by-side build uses the separate video application ID as described in [ANDROID-41.md](ANDROID-41.md).

Validation: run `node --test tests/studio-video-room.test.cjs` from the repository root. The test uses the real video script with a mocked host and SDK; live network, capture, and device layout still require physical-device testing.
