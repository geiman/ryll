//! GLZ references count pixels in the order the image they refer to was
//! sent in, whichever way up that image, or the one referring, is drawn.

#![cfg(feature = "glz")]

use shakenfist_spice_compression::{decompress_glz, decompress_glz_and_insert, GlzDictionary};

fn runtime() -> tokio::runtime::Runtime {
    tokio::runtime::Builder::new_current_thread()
        .enable_time()
        .build()
        .expect("current-thread runtime")
}

/// A 2x3 RGB32 image with `body` as its compressed data.
fn glz_2x3(image_id: u64, top_down: bool, body: &[u8]) -> Vec<u8> {
    let mut data = b"  ZL".to_vec();
    data.extend_from_slice(&[0, 1, 0, 1, if top_down { 0x18 } else { 0x08 }]);
    for value in [2u32, 3, 8] {
        data.extend_from_slice(&value.to_be_bytes());
    }
    data.extend_from_slice(&image_id.to_be_bytes());
    data.extend_from_slice(&1u32.to_be_bytes()); // window head dist
    data.extend_from_slice(body);
    data
}

/// Six literal pixels, whose blues are 1 to 6.
fn six_blues() -> Vec<u8> {
    let mut body = vec![5];
    body.extend((1..=6).flat_map(|blue| [blue, 0, 0]));
    body
}

/// A literal, three pixels from the image before, from its second pixel
/// on and so across the end of a row, and two more literals.
const REFERRING: &[u8] = &[0, 7, 0, 0, 0x61, 0, 1, 1, 8, 0, 0, 9, 0, 0];

fn blues(pixels: &[u8]) -> Vec<u8> {
    pixels.as_chunks::<4>().0.iter().map(|p| p[2]).collect()
}

#[test]
fn references_count_pixels_in_the_order_they_were_sent() {
    let rt = runtime();
    for first_top_down in [true, false] {
        for second_top_down in [true, false] {
            let dict = GlzDictionary::new();
            let decode = |id, top_down, body: &[u8]| {
                let data = glz_2x3(id, top_down, body);
                let image = rt.block_on(decompress_glz_and_insert(&data, &dict));
                blues(&image.expect("decode").pixels)
            };
            assert_eq!(
                decode(1, first_top_down, &six_blues()),
                match first_top_down {
                    true => [1, 2, 3, 4, 5, 6],
                    false => [5, 6, 3, 4, 1, 2],
                }
            );
            assert_eq!(
                decode(2, second_top_down, REFERRING),
                match second_top_down {
                    true => [7, 2, 3, 4, 8, 9],
                    false => [8, 9, 3, 4, 7, 2],
                },
                "first top down: {first_top_down}"
            );
        }
    }
}

#[test]
fn inserting_and_not_inserting_return_the_same_image() {
    let rt = runtime();
    for top_down in [true, false] {
        let data = glz_2x3(1, top_down, &six_blues());
        let dict = GlzDictionary::new();
        let plain = rt.block_on(decompress_glz(&data, &dict)).unwrap();
        assert!(dict.is_empty());
        let inserted = rt.block_on(decompress_glz_and_insert(&data, &dict));
        assert_eq!(plain.pixels, inserted.unwrap().pixels);
        assert_eq!(dict.image_ids(), [1]);
    }
}

#[test]
fn an_image_that_fails_to_decode_leaves_the_dictionary_alone() {
    let rt = runtime();
    let dict = GlzDictionary::new();
    let first = glz_2x3(1, true, &six_blues());
    rt.block_on(decompress_glz_and_insert(&first, &dict))
        .unwrap();
    // Another image 1, which refers to a pixel before its own start.
    let bad = glz_2x3(1, true, &[0x21, 0x00, 0x00]);
    assert!(rt.block_on(decompress_glz_and_insert(&bad, &dict)).is_err());

    let second = glz_2x3(2, true, REFERRING);
    let image = rt.block_on(decompress_glz_and_insert(&second, &dict));
    assert_eq!(blues(&image.unwrap().pixels), [7, 2, 3, 4, 8, 9]);
}
