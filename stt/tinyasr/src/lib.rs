//! C entry points for stt/tinyasr.c around the tinyasr library: one finished
//! recording, German, full-context pass. The voice activity model is part of
//! the program, the recognizer is the file the service has checked.
use std::ffi::c_void;
use tinyasr::{Files, Models, Transcription};

static VAD: &[u8] = include_bytes!("/upstream/models/silero_vad.onnx");
/// Words of the device that a general model rarely expects. A preference only,
/// everything else can still be recognized.
const WORDS: [&str; 12] = ["Computer", "Akku", "Batterie", "RAM", "CPU", "Prozessor", "Speicher",
    "Arbeitsspeicher", "Stoppuhr", "Übersicht", "Uhr", "Timer"];
const WORD_SCORE: f32 = 1.5;
const BEAM: usize = 4;

/// NULL if the model cannot be used.
/// # Safety
/// `model` points to `len` readable bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn majel_tiny_open(model: *const u8, len: usize, threads: u32) -> *mut c_void {
    let asr = unsafe { std::slice::from_raw_parts(model, len) };
    match Models::load(Files { asr, vad: VAD }) {
        Ok(mut m) => {
            m.set_threads(threads as usize);
            Box::into_raw(Box::new(m)).cast()
        }
        Err(_) => std::ptr::null_mut(),
    }
}

/// Writes the UTF-8 text without a terminator. Returns its length, -1 on an
/// error or if it does not fit: never a shortened text.
/// # Safety
/// `m` comes from `majel_tiny_open`, `pcm` has `n` samples, `out` has `cap` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn majel_tiny_run(m: *const c_void, pcm: *const f32, n: usize, out: *mut u8, cap: usize) -> isize {
    let (m, pcm) = unsafe { (&*m.cast::<Models>(), std::slice::from_raw_parts(pcm, n)) };
    let Ok(mut t) = Transcription::new(m, "de", BEAM) else { return -1 };
    t.set_context_phrases(&WORDS, WORD_SCORE);
    t.push(pcm);
    t.finish();
    let mut text = String::new();
    for w in t.by_ref().flatten() {
        if !text.is_empty() && !w.join {
            text.push(' ');
        }
        text.push_str(&w.text);
    }
    if text.len() > cap {
        return -1;
    }
    unsafe { std::ptr::copy_nonoverlapping(text.as_ptr(), out, text.len()) };
    text.len() as isize
}
