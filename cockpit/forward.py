#!/usr/bin/env python3
"""forward.py ADDRESS PORT SOCKET: passes every connection to ADDRESS:PORT on to the Unix socket, byte by byte, both ways.

For a cockpit that has no network of its own. ADDRESS is one address of this machine; "all of them" is refused."""
import asyncio
import socket
import sys
from ipaddress import ip_address


async def pump(reader, writer):
    try:
        while data := await reader.read(65536):
            writer.write(data)
            await writer.drain()
        writer.write_eof()
    except (OSError, asyncio.CancelledError):
        writer.close()


async def main(address, port, path):
    async def one(reader, writer):
        writer.get_extra_info("socket").setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        try:
            r, w = await asyncio.open_unix_connection(path)
        except OSError:
            return writer.close()
        await asyncio.gather(pump(reader, w), pump(r, writer))
        for x in (w, writer):
            x.close()
    server = await asyncio.start_server(one, address, port)
    print("listening", flush=True)
    async with server:
        await server.serve_forever()

if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    if ip_address(sys.argv[1]).is_unspecified:
        sys.exit("forward.py: name one address, not all of them")
    asyncio.run(main(sys.argv[1], int(sys.argv[2]), sys.argv[3]))
