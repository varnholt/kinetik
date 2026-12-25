#pragma once

// Letters the interface font (Inter) does not have: Japanese kana and kanji, from a bundled subset
// of Noto Sans JP. They show up in file names, so a project in a Japanese folder reads as itself.
// The desktop editor carries the font inside the program. The browser page downloads it only
// when it first has such a letter to draw, so the page does not get bigger for everyone else.

// Merges the letters into the text font added last, at its size in pixels. Before the browser
// page has the font, a stand-in starts the download when such a letter is asked for.
void mergeFallbackLetters(float pixels);

// True once after the browser page has downloaded the font: the fonts must be made again to use
// it. Always false on the desktop, where the font is there from the start.
bool takeFallbackFontArrival();
