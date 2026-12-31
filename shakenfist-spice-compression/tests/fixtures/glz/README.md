# GLZ image sequence

94 images made by spice-server's own GLZ encoder, one after another with
one dictionary, so that most refer to earlier ones. 62 are bottom-up.
[`glz_encoder_sequence.rs`](../../glz_encoder_sequence.rs) decodes them in
order.

- `sequence.bin`: for each image, a little-endian u32 length and then its
  GLZ stream, which starts at the `"  ZL"` magic. All are RGB32.
- `sequence.rgba.lz4`: what the images should look like, one after
  another, as R,G,B,A with A = 255 and the top row first. It is a
  little-endian u32 size and then one LZ4 block, which lz4_flex's
  `decompress_size_prepended` reads. The generator takes these pixels from
  what it gave the encoder, never from a decode.

Two full screens of 480x300 come first, then 80 small images, then 12 of
various sizes. Between them they have what streams written by hand do not:

| | Longest | Why it matters |
|---|---|---|
| Run | 1614 pixels | its length takes several extension bytes |
| Offset into an image | 143,556 pixels | over 131,071, so it takes the last offset byte |
| Distance to an image | 92 images | over 63, so it takes a distance extension byte |

The window is small enough that the first image has left it by the end.

## Making them again

[`make_fixtures.c`](../../../../tools/glz-fixtures/make_fixtures.c) is
built with the encoder from spice-server's source, which is not in this
repository. In a `debian:trixie` container, from the top of this one:

```
apt-get update
apt-get install -y gcc git libc6-dev pkg-config libglib2.0-dev \
    libspice-protocol-dev liblz4-dev
git clone --branch v0.16.0 --recurse-submodules \
    https://gitlab.freedesktop.org/spice/spice.git /tmp/spice
mkdir /tmp/empty && touch /tmp/empty/config.h
gcc -o /tmp/make_fixtures -DRED_COMMON_H_ \
    -include errno.h -include stdbool.h -include glib.h \
    -I/tmp/empty -I/tmp/spice/server \
    -I/tmp/spice/subprojects/spice-common \
    $(pkg-config --cflags glib-2.0 spice-protocol) \
    tools/glz-fixtures/make_fixtures.c \
    /tmp/spice/server/glz-encoder.c /tmp/spice/server/glz-encoder-dict.c \
    $(pkg-config --libs glib-2.0 liblz4) -lpthread
/tmp/make_fixtures shakenfist-spice-compression/tests/fixtures/glz
```

`-DRED_COMMON_H_` leaves out `red-common.h`, which the encoder does not
need and which wants headers that only a full build of spice makes. With
liblz4 1.10.0 this writes the same files, byte for byte.
