# PiPlayNow Network Protocol Specification

This document specifies the custom UDP-based network protocol used in the PiPlayNow game streaming system.

## Protocol Overview

PiPlayNow uses a custom low-latency UDP protocol optimized for real-time video streaming. The protocol prioritizes speed over reliability, with the assumption that:

1. Video frames are independent (using I-frames or low GOP size)
2. Dropped frames are preferable to delayed frames
3. The protocol operates on a reliable local network

## Packet Structure

Each UDP packet consists of a 16-byte header followed by the payload:

```
+----------------+----------------+----------------+----------------+
| Byte 0-3       | Byte 4-7       | Byte 8-11      | Byte 12-15     |
+----------------+----------------+----------------+----------------+
| Magic Number   | Frame ID       | Packet Index   | Total Packets  |
| (0x504C4159)   | (uint32_t)     | (uint32_t)     | (uint32_t)     |
+----------------+----------------+----------------+----------------+
| Timestamp (microseconds since epoch)                              |
| (uint64_t)                                                        |
+----------------+----------------+----------------+----------------+
| Payload (encoded video data)                                     ...
+----------------+----------------+----------------+----------------+
```

### Header Fields

- **Magic Number** (4 bytes): Always "PLAY" (0x504C4159) to identify PiPlayNow packets
- **Frame ID** (4 bytes): Monotonically increasing frame counter
- **Packet Index** (4 bytes): Index of this packet within the current frame (0-based)
- **Total Packets** (4 bytes): Total number of packets for the current frame
- **Timestamp** (8 bytes): Microsecond-precision timestamp when the frame was sent

### Payload

The payload contains the encoded H.264 video data. For frames larger than the MTU (typically 1500 bytes minus header overhead), the frame is split across multiple packets.

## Packet Fragmentation and Reassembly

For frames that exceed the MTU size:

1. The encoder output is split into multiple packets
2. Each packet contains the same Frame ID but different Packet Index
3. The client reassembles the complete frame based on Frame ID and Packet Index
4. If any packet in a frame is missing, the entire frame is discarded

## Timing and Jitter Handling

### Server-side

1. Each frame is timestamped with microsecond precision
2. Frames are sent at regular intervals based on the target frame rate
3. No explicit rate control is implemented - the server sends frames as they become available

### Client-side

1. Client measures network jitter based on timestamp differences
2. Client maintains a small adaptive buffer (1-3 frames) to handle jitter
3. Frames that arrive too late (beyond the jitter buffer) are discarded

## Error Handling

### Packet Loss

- No explicit recovery mechanism for lost packets
- If a packet is lost, the entire frame is discarded
- Client will display the previous frame until a complete new frame is received

### Connection Issues

- Client detects connection issues if no packets are received for a timeout period (default: 5 seconds)
- Server does not track client state (purely unidirectional streaming)

## Future Enhancements

### Planned Protocol Improvements

1. **Quality Adaptation**
   - Client sends periodic feedback on network conditions
   - Server adjusts encoding parameters based on feedback

2. **Forward Error Correction**
   - Add Reed-Solomon error correction for critical frame data
   - Allow recovery from partial packet loss

3. **QUIC Protocol Integration**
   - Replace custom UDP with QUIC for improved reliability
   - Leverage congestion control and encryption

4. **Controller Input Channel**
   - Add bidirectional communication for gamepad input
   - Implement predictive input to reduce perceived latency

## Performance Considerations

### Latency Optimization

- Minimize header size and processing overhead
- No acknowledgments or retransmission requests
- Direct socket-to-socket communication without intermediate buffering

### Network Requirements

- Recommended: 1 Gbps wired LAN connection
- Minimum bandwidth: 20 Mbps for 1080p/30fps
- Recommended bandwidth: 50 Mbps for 1080p/60fps
- Expected packet loss: < 0.1% on wired LAN
