#!/usr/bin/env python3
"""realesr-general-x4v3.pth (Real-ESRGAN, BSD-3-Clause) -> builder/upscale.bin: half floats, layer after layer, as builder/upscale.hpp reads them.

make_upscaler.py https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesr-general-x4v3.pth (downloaded) builder/upscale.bin"""
import collections
import pickle
import sys
import zipfile

import numpy as np

def load(p):
    z=zipfile.ZipFile(p);pk=[n for n in z.namelist() if n.endswith('data.pkl')][0];base=pk[:-8]
    class U(pickle.Unpickler):
        def find_class(s,m,n):
            if n=='_rebuild_tensor_v2': return lambda st,off,size,stride,*a:np.lib.stride_tricks.as_strided(st[off:],size,[x*st.itemsize for x in stride]).copy()
            if n=='OrderedDict': return collections.OrderedDict
            if n.endswith('Storage'): return n
            if n=='_rebuild_parameter': return lambda d,*a:d
            raise Exception(m+n)
        def persistent_load(s,i): return np.frombuffer(z.read(base+'data/'+i[2]),{'FloatStorage':'<f4','HalfStorage':'<f2'}[i[1]])
    d=U(z.open(pk)).load();return d.get('params_ema',d.get('params',d))
with open(sys.argv[2], 'wb') as f:
    for v in load(sys.argv[1]).values():
        f.write(np.ascontiguousarray(v.transpose(2, 3, 1, 0) if v.ndim == 4 else v).astype('<f2').tobytes())  # row, column, in, out
