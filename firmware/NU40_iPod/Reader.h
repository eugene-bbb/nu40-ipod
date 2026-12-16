// E-book reader (ported from NU40_Ebook_Reader). The text comes from the
// iPhone app over BLE instead of a PC over USB serial.
//
// Request/response (device -> app, reply ends with 0x03):
//   LIST            -> "BOOKS <n>\n<title>\n...\x03"
//   OPEN <i>        -> "OK\x03"
//   GET <s> <count> -> "LINES <s> <count> <total>\n<line>\n...\x03"   (s = -1: bookmark)
//   MARK <line>     -> (no reply)
#pragma once
#include <Arduino.h>
#include "Input.h"

enum ReaderResult { RD_OK, RD_NO_LINK, RD_EMPTY };

ReaderResult readerLoadLibrary();            // asks the phone for the book list (blocks)
int          readerBookCount();
const char*  readerBookTitle(int i);

bool readerOpen(int index);                  // opens a book and shows its first page
void readerClose();                          // saves the bookmark, gives the display back to the UI
void readerEvent(InputEvent e);              // button events while reading
void readerEncoder(int delta);               // knob turns while reading (+ = clockwise)
void readerTick();                           // bookmark save + footer refresh
void readerRefresh();                        // repaint the page region (after a banner covered it)
void readerRepaintAll();                     // repaint everything (after a full-screen overlay)
