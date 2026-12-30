# Which textures a device gets

The app asks the device once, at its start: BC where the GPU reads it, else ETC2. Its log says which
("GPU: ..., BC textures"). Both are made while a level loads, of the same pictures in the player's own copy.

| Textures | Which ones |
|---|---|
| **BC** | iPhones and iPads with an A17 Pro, A18, A19, M3 or newer: iPhone 15 Pro and Pro Max, all of iPhone 16 and later, iPad mini (A17 Pro), iPad Air (M3) and later, iPad Pro (M4) and later |
| **either** | iPads with an M1 or M2: Apple says that some of them read BC. The app takes what the device says |
| **ETC2** | everything older that has iOS 15, with an A8 to A16: iPhone 6s to 14 Pro Max, iPhone 15 and 15 Plus, SE of every year, iPad (A16) and before, iPad mini 4 to 6, iPad Air 2 to 4, iPad Pro before the M1. Also every device with an iOS before 16.4, as nobody can ask there |

The chips are from Apple's Metal Feature Set Tables of October 23, 2026: ETC2 from family Apple2 (A8) on without exception,
BC from Apple9 (A17 Pro, M3) on, and for some iPads of Apple7 and Apple8. Which device has which chip is from general
knowledge.

## What is known of ETC2, and what is not

No test of ours has shown it on a real device yet. So every device that would use it tries it at each start: it copies tiles into
a texture of three layers, just as a level does, and has the GPU read them. If they come out wrong, and the
same without compression right, pages are not compressed: less sharp, as the same memory holds an eighth or a quarter of them, but
not black. The log says "ETC2 tried: ... right".

In the simulator of the build machine they do come out wrong: the texture holds exactly the bytes that were given, and a shader reads
0 0 0 0 out of it, even for alpha in a format that has none. That is taken for a fault of the simulator's GPU, which has to
imitate ETC2. It says nothing about a phone, where the hardware reads it. Measured on Linux:

- The bytes are the same on a processor like that of a phone (arm64, under an emulator): 120 pages of six levels, in BC and
  in ETC2, and the test level of the app.
- Our decoder and one by somebody else (texture2ddecoder 1.0.6) make the same of 400,000 random blocks, of all five kinds
  and with alpha, and of 3842 pictures of our encoder from 1x1 to 21x21 with all their mips. So what our encoder writes
  is ETC2 as others read it: the order of the bytes and of the pixels, and alpha before colour.
- 280 pages from 14 levels, both ways from the same pixels, decoded by that other one. Mean difference per colour, of 255:

| | ETC2 | BC | worst page, ETC2 | worst page, BC |
|---|---|---|---|---|
| colours | 1.15 | 1.37 | 3.3 | 4.3 |
| colours with holes | 1.12 | 1.32 | 2.7 | 3.4 |
| what reflects (normals, 32 pixels wide) | 3.10 | 3.38 | 15.0 | 18.9 |

  Single pixels can be further off than with BC: at worst 83 of 255 instead of 55 in colours. In what reflects large
  errors are somewhat more frequent (30.9 against 32.4 dB), though the mean is smaller.
- Memory: the same to the byte. ETC2 takes the place of BC1, ETC2 with EAC alpha that of BC3.
- Time to load, on four cores of the machine that measured: Wasteland 5.4 instead of 4.7 seconds, prison 3.3 instead of
  2.7. A page that is read while playing takes 1.3 instead of 0.8 ms of one thread that does nothing else.
- Bytes per row, sizes of mips and places in the pools are worked out as for BC, which a real phone has shown. Neither has an sRGB
  variant here: the shaders want colours as they are stored.

## Ideas for later, if somebody with such a phone complains

- **Uncompressed pages with 2 bytes instead of 4.** The app keeps up to 4096 uncompressed pages with less than 1500 MB free, up to 8192
  above. At 2048 large walls close by were smeared, at 4096 they are soft, at 8192 hardly different from compressed. With 2 bytes an
  iPhone 8 would have about 7700. Against it: dark walls may show bands, and pages with holes need a format with alpha.
- **Letting go of the pages in the background.** About 180 MB less on small phones, so iOS may keep the app longer. The picture
  would be blurred for some seconds on the way back.
