# Host test: python3 -m grpc_tools.protoc -I flipperzero-protobuf --python_out=. flipperzero-protobuf/*.proto; gcc -I../src rpc_harness.c ../src/rpc.c -o harness; python3 rpc_test.py
import subprocess, random
import flipper_pb2, gui_pb2
from google.protobuf.internal.decoder import _DecodeVarint32
from google.protobuf.internal.encoder import _VarintBytes

out = subprocess.run(["./harness"], capture_output=True, text=True).stdout.split("\n")
for line in filter(None, out):
    name, hx = line.split()
    raw = bytes.fromhex(hx)
    ln, pos = _DecodeVarint32(raw, 0)
    assert pos + ln == len(raw), name
    m = flipper_pb2.Main(); m.ParseFromString(raw[pos:])
    print(name, "->", m.WhichOneof("content"), "id", m.command_id, str(getattr(m, m.WhichOneof("content"))).replace("\n", " "))

def delim(m):
    b = m.SerializeToString(); return _VarintBytes(len(b)) + b

random.seed(1)
data = bytes(random.getrandbits(8) for _ in range(1024))
f = flipper_pb2.Main(); f.gui_screen_frame.data = data; f.gui_screen_frame.orientation = gui_pb2.VERTICAL
r = flipper_pb2.Main(); r.command_id = 7; r.empty.SetInParent()
e = flipper_pb2.Main(); e.command_id = 8; e.command_status = 20; e.empty.SetInParent()
big = flipper_pb2.Main(); big.command_id = 9; big.storage_read_response.file.data = b"x" * 3000
stream = delim(r) + delim(f) + delim(big) + delim(e) + delim(f)
s = 0
for b in data: s = (s * 31 + b) & 0xffffffff
print("expected frame sum", s)
for chunk in (1, 7, 411, 5000):
    res = subprocess.run(["./harness", stream.hex(), str(chunk)], capture_output=True, text=True).stdout.strip().split("\n")
    print("chunk", chunk, res)
