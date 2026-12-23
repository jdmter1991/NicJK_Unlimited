"""Reads the moves of the fighters out of the program of the game, default.xbe.

  image.py     the program in memory, and the check which version it is
  x86.py       decodes instructions
  values.py    values that are not known yet, as expressions
  machine.py   carries out instructions on such values
  flat.py      the same on known values, for the program's own set-up code
  script.py    the game around a script function: variables, calls, sequences
  flow.py      follows all ways through a function
  code.py      writes them as a code list
  known.py     the dictionary: what the functions and variables of the known version mean
  setup.py     what a class declares: sequences, steps, handlers
  classes.py   what belongs to a class: values, states, handlers, wall rules, spawned objects
  reader.py    all of it as program.json
  prove.py     runs the original code and the lists side by side
  command.py   "rots.py moves"
  compile.py   program.json, tables and clips as rots.dat for the engine, with bytecode.py
"""
