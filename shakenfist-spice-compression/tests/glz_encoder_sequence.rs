//! A sequence of images from spice-server's own GLZ encoder, which share a
//! dictionary. `fixtures/glz/README.md` says what is in it and how it was
//! made.

#![cfg(all(feature = "glz", feature = "lz4"))]

use shakenfist_spice_compression::{decompress_glz_and_insert, GlzDictionary};

const STREAMS: &[u8] = include_bytes!("fixtures/glz/sequence.bin");
const EXPECTED: &[u8] = include_bytes!("fixtures/glz/sequence.rgba.lz4");

#[test]
fn images_from_the_servers_encoder_decode_to_what_it_was_given() {
    let rt = tokio::runtime::Builder::new_current_thread()
        .enable_time()
        .build()
        .expect("current-thread runtime");
    let expected = lz4_flex::block::decompress_size_prepended(EXPECTED).expect("expected pixels");

    let dict = GlzDictionary::new();
    let (mut streams, mut expected) = (STREAMS, expected.as_slice());
    let mut images = 0;
    while let Some((len, rest)) = streams.split_first_chunk::<4>() {
        let (stream, rest) = rest.split_at(u32::from_le_bytes(*len) as usize);
        streams = rest;

        let image = rt
            .block_on(decompress_glz_and_insert(stream, &dict))
            .unwrap_or_else(|e| panic!("image {images}: {e}"));
        let (pixels, rest) = expected.split_at(image.pixels.len());
        expected = rest;
        // Not assert_eq, which would print them all.
        assert!(image.pixels == pixels, "image {images} is wrong");

        // As the display channel does, so that this also fails if an image
        // refers to one that has been let go.
        let oldest = image.image_id - u64::from(image.win_head_dist);
        dict.evict_older_than(oldest);
        images += 1;
    }
    assert_eq!(images, 94);
    assert!(expected.is_empty());
}
