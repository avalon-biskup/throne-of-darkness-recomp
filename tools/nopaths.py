"""nopaths.py FILE... : the libraries and programs note the folder they were built in (rpaths, FFmpeg's configure line); replaces it, same length."""
import os, sys
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).encode()
new = (b'/build' + b'/' * len(root))[:len(root)]; assert len(root) > 6
for p in sys.argv[1:]:
    d = open(p, 'rb').read()
    if root in d: open(p, 'wb').write(d.replace(root, new))
