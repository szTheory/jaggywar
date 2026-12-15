# Notices for the recorded compiled image

`hello.hex` is a flat 68000 image linked from two sets of code under different
terms. The image combines MIT-0 modules (the upstream start files, C library and
example program) with libgcc under the GNU General Public License version 3 or
later with the GCC Runtime Library Exception, version 3.1. The full texts are
beside this file: `COPYING.RUNTIME` (the exception) and `COPYING3` (GNU General
Public License version 3).

## Upstream modules: MIT No Attribution

The `rt/` and `examples/` sources come from
<https://github.com/budfolk/jaguar-tools> at revision
`d1ed211e505f66b8a651c4a9da3fe6d3cf21757f`. Its `LICENSE-games.md` places them
under MIT No Attribution (MIT-0):

> Copyright (c) 2026 Budfolk
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
> documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
> rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
> WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
> COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## libgcc routines

The image links four members of the m68000 `libgcc.a` of GCC 16.2.0:
`_modsi3`, `_divsi3`, `_udivsi3` and `_mulsi3`. Their source is
`libgcc/config/m68k/lb1sf68.S` at tag `releases/gcc-16.2.0`
(<https://github.com/gcc-mirror/gcc>), which opens with this notice:

```c
/* libgcc routines for 68000 w/o floating-point hardware.
   Copyright (C) 1994-2026 Free Software Foundation, Inc.

This file is part of GCC.

GCC is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This file is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

Under Section 7 of GPL version 3, you are granted additional
permissions described in the GCC Runtime Library Exception, version
3.1, as published by the Free Software Foundation.

You should have received a copy of the GNU General Public License and
a copy of the GCC Runtime Library Exception along with this program;
see the files COPYING3 and COPYING.RUNTIME respectively.  If not, see
<http://www.gnu.org/licenses/>.  */
```
