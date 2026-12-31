"""egg: the surround view (surround/) for Python, through the shared library of egg.cc.

  g++ -std=c++20 -O2 -fPIC -shared -pthread cockpit/egg.cc surround/surround.cc -o libegg.so"""
import ctypes as C

import numpy as np

D = C.POINTER(C.c_double)


class Egg:
    def __init__(self, library, cameras, params=""):
        """CAMERAS [(name, (x, y, z, yaw, pitch, roll), (w, h, fx, fy, cx, cy, k1, k2, k3, k4))]: metres and degrees, x forward, y left."""
        lib = self.lib = C.CDLL(str(library))
        lib.egg_new.restype, lib.egg_error.restype = C.c_void_p, C.c_char_p
        lib.egg_new.argtypes = [C.c_char_p, C.c_char_p, D, C.c_int]
        for f in (lib.egg_error, lib.egg_width, lib.egg_height):
            f.argtypes = [C.c_void_p]
        lib.egg_draw.argtypes = [C.c_void_p, C.POINTER(C.c_void_p), C.c_int, C.c_double, C.c_double, C.c_double, D, C.c_int, D, C.c_int,
                                 C.c_double, C.c_double, C.c_int, C.c_double, C.c_double, C.c_char_p, C.c_char_p, C.c_void_p]
        lib.egg_draw.restype = None
        rows = np.array([tuple(pose) + tuple(lens) for _, pose, lens in cameras], np.float64)
        self.names, self.sizes = [c[0] for c in cameras], [(int(c[2][1]), int(c[2][0]), 3) for c in cameras]
        self.h = lib.egg_new(params.encode(), ",".join(self.names).encode(), rows.ctypes.data_as(D), len(rows))
        error = lib.egg_error(self.h).decode()
        if error:
            raise ValueError(error)
        self.shape = (lib.egg_height(self.h), lib.egg_width(self.h), 3)

    def draw(self, frames, v, omega, dt, boxes=(), lines=(), forward=0.0, left=0.0, squeeze=False, v_max=1.5, w_max=1.0, mode="", reason=""):
        """FRAMES {name: BGR array}; one that is missing is hatched: do not pass an old one. BOXES, LINES: see egg.cc. → a BGR array."""
        keep, ptr = [], (C.c_void_p * len(self.names))()
        for i, (name, size) in enumerate(zip(self.names, self.sizes)):
            f = frames.get(name)
            if f is not None:
                f = np.ascontiguousarray(f, np.uint8)
                if f.shape != size:
                    raise ValueError("%s: %s instead of %s" % (name, f.shape, size))
                keep.append(f)
                ptr[i] = f.ctypes.data
        b, l = np.array(boxes, np.float64).reshape(-1, 8), np.array(lines, np.float64).reshape(-1, 7)
        out = np.empty(self.shape, np.uint8)
        self.lib.egg_draw(self.h, ptr, len(ptr), v, omega, dt, b.ctypes.data_as(D), len(b), l.ctypes.data_as(D), len(l), forward, left,
                          int(squeeze), v_max, w_max, mode.encode("ascii", "replace"), reason.encode("ascii", "replace"), out.ctypes.data)
        return out
