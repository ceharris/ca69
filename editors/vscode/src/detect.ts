// Whether a file's text is an ld69 configuration: after blanks and
// comments, a section name (MEMORY, SEGMENTS, FILES, SYMBOLS or
// FEATURES, in any case), then `{`.

// A comment must end at a line feed, so that a run of `#`s can be
// matched only one way (it would otherwise take exponential time).
const FIRST_SECTION = /^(?:\s|#[^\n]*\n)*(?:memory|segments|files|symbols|features)\s*\{/i;

// How much of a file to read: the first section starts near the top,
// after a comment, if any, of a reasonable length.
export const DETECT_LENGTH = 4096;

export function isLinkerConfig(text: string): boolean {
    return FIRST_SECTION.test(text.slice(0, DETECT_LENGTH));
}
