// A machine's side of the serial port: loads programs, and is its teletype.
#pragma once
#include "byte_queue.h"
#include "tape.h"

class SerialConsole {
public:
    // hint says how to run a loaded program. note shows a message on the panel,
    // and print shows what the program prints.
    SerialConsole(retro::TapeLoader &loader, retro::TtyQueue &ttyIn, retro::TtyQueue &ttyOut, const char *hint,
                  void (*note)(const char *), void (*print)(char))
        : _loader(loader), _ttyIn(ttyIn), _ttyOut(ttyOut), _hint(hint), _note(note), _print(print) {}

    // Lines starting with ; or : are tape records. Everything else is typed on
    // the teletype.
    void receive(char c);
    size_t send(char *out, size_t max);

private:
    retro::TapeLoader &_loader;
    retro::TtyQueue &_ttyIn, &_ttyOut;
    const char *const _hint;
    void (*const _note)(const char *);
    void (*const _print)(char);

    char _line[600];
    size_t _length = 0;
    bool _lineStart = true;
    char _previous = 0;
    uint32_t _lastRecord = 0;
    retro::ByteQueue<512> _replies;

    void loadRecord();
};
