package io.github.imaboli.voxcam;

import java.io.Closeable;
import java.io.IOException;
import java.io.InputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.Socket;
import java.net.SocketException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * The phone's side of the protocol: finding computers and keeping one session.
 * Plain Java so it can be tested on a computer. Use from one background thread.
 */
final class Link implements Closeable {
    enum State { SEARCHING, CONNECTING, LIVE, PAUSED, NO_OUTPUT, MUTED, BUSY }

    static final class Computer {
        final String name;
        final InetAddress address;

        Computer(String name, InetAddress address) {
            this.name = name;
            this.address = address;
        }
    }

    private final DatagramSocket socket;
    private final byte[] hello;
    private final boolean fixed;
    private final byte[] in = new byte[512];
    // the USB cable: TCP through adb, every packet after its length
    private final boolean usb;
    private Socket tcp;
    private long lastDial;
    private final byte[] frame = new byte[514];
    private int have;
    private InetAddress from;
    private String computer;
    private InetAddress target;
    private int flags, seq, loss;
    // the settings the computer reported, by Protocol.KEY_*
    private final int[] reported = new int[Protocol.KEYS];
    // changes asked for here that the computer has not confirmed yet; -1 = none
    private final int[] wanted = new int[Protocol.KEYS];
    private long lastHello, lastSearch, lastStatus;

    /**
     * @param wanted  name of the computer to look for, or null for any
     * @param address where it was last seen, or null
     * @param fixed   the user typed the address: never switch to another one
     */
    Link(String phone, String wanted, InetAddress address, boolean fixed) throws SocketException {
        this(phone, wanted, address, fixed, false);
    }

    /** @param usb talk over the cable: the address must be this phone itself */
    Link(String phone, String wanted, InetAddress address, boolean fixed, boolean usb) throws SocketException {
        this.usb = usb;
        byte[] name = phone.getBytes(Protocol.UTF8);
        hello = new byte[Protocol.HEADER + Math.min(name.length, 63)];
        Protocol.header(hello, Protocol.HELLO, 0);
        System.arraycopy(name, 0, hello, Protocol.HEADER, hello.length - Protocol.HEADER);
        java.util.Arrays.fill(this.wanted, -1);
        computer = wanted;
        target = address;
        this.fixed = fixed;
        socket = new DatagramSocket();
        socket.setBroadcast(true);
        socket.setSoTimeout(1);
    }

    /** Sends what is due and reads replies. Call about every 10 ms. */
    void tick(long now) {
        if (target != null && now - lastHello >= (lastStatus == 0 || now - lastStatus > 1000 ? 100 : 500)) {
            lastHello = now;
            send(hello, target);
            for (int key = 1; key < wanted.length; key++) {
                if (wanted[key] >= 0) sendSet(key, wanted[key]);
            }
        }
        // Nothing heard: the computer is not running yet, or its address changed.
        boolean lost = lastStatus == 0 || now - lastStatus > 1500;
        if (!fixed && lost && now - lastSearch >= 300) {
            lastSearch = now;
            byte[] ask = discoverPacket();
            for (InetAddress a : broadcasts()) send(ask, a);
        }
        if (usb) dial(now);
        for (int i = 0; i < 4; i++) {
            int n = receive();
            if (n < 0) return;
            boolean status = Protocol.is(in, n, Protocol.STATUS);
            if (!(status || Protocol.is(in, n, Protocol.OFFER)) || n < Protocol.HEADER + Protocol.STATE) continue;
            String name = name(in, n);
            if (status && from.equals(target)) {
                flags = in[Protocol.HEADER];
                reported[Protocol.KEY_MUTE] = (flags & Protocol.MUTED) != 0 ? 1 : 0;
                reported[Protocol.KEY_NOISE] = in[Protocol.HEADER + 1];
                reported[Protocol.KEY_BOOST] = in[Protocol.HEADER + 2];
                loss = in[Protocol.HEADER + 3];
                reported[Protocol.KEY_AMBIENT] = in[Protocol.HEADER + 4];
                reported[Protocol.KEY_FILTER] = in[Protocol.HEADER + 5];
                reported[Protocol.KEY_MODE] = in[Protocol.HEADER + 6];
                for (int key = Protocol.KEY_CAMERA; key < Protocol.KEYS; key++) {
                    reported[key] = in[Protocol.HEADER + key];
                }
                for (int key = 1; key < Protocol.KEYS; key++) {
                    if (wanted[key] == reported[key]) wanted[key] = -1;
                }
                computer = name;
                lastStatus = now;
            } else if (!status && !fixed && lost && (computer == null || computer.equals(name))) {
                target = from;
                lastHello = 0;
            }
        }
    }

    State state(long now) {
        if (target == null) return State.SEARCHING;
        if (lastStatus == 0 || now - lastStatus > 2000) return State.CONNECTING;
        if ((flags & Protocol.BUSY) != 0) return State.BUSY;
        if ((flags & Protocol.ON) == 0) return State.PAUSED;
        if ((flags & Protocol.READY) == 0) return State.NO_OUTPUT;
        if (muted()) return State.MUTED;
        return State.LIVE;
    }

    /** Asks the computer to change a setting (see Protocol.KEY_*). */
    void set(int key, int value) {
        wanted[key] = value;
        if (target != null) sendSet(key, value);
    }

    private void sendSet(int key, int value) {
        byte[] p = new byte[Protocol.HEADER + 2];
        Protocol.header(p, Protocol.SET, 0);
        p[Protocol.HEADER] = (byte) key;
        p[Protocol.HEADER + 1] = (byte) value;
        send(p, target);
    }

    /** A setting (Protocol.KEY_*): what was asked for here, else what the computer says. */
    int get(int key) {
        return wanted[key] >= 0 ? wanted[key] : reported[key];
    }

    boolean muted() {
        return get(Protocol.KEY_MUTE) == 1;
    }

    int loss() {
        return loss;
    }

    InetAddress address() {
        return target;
    }

    String computer() {
        return computer;
    }

    /** @param packet HEADER bytes of room followed by 480 samples. Sent only while live. */
    void audio(byte[] packet, long now) {
        if (state(now) != State.LIVE) return;
        Protocol.header(packet, Protocol.AUDIO, seq++);
        send(packet, target);
    }

    @Override
    public void close() {
        if (target != null) {
            byte[] bye = new byte[Protocol.HEADER];
            Protocol.header(bye, Protocol.BYE, 0);
            send(bye, target);
        }
        hangUp();
        socket.close();
    }

    private void send(byte[] data, InetAddress to) {
        try {
            if (!usb) {
                socket.send(new DatagramPacket(data, data.length, to, Protocol.PORT));
            } else if (tcp != null) {
                byte[] out = new byte[data.length + 2];
                out[0] = (byte) data.length;
                out[1] = (byte) (data.length >> 8);
                System.arraycopy(data, 0, out, 2, data.length);
                tcp.getOutputStream().write(out);
            }
        } catch (IOException ignored) {
            // network briefly unavailable, or an interface that can't broadcast
            if (usb) hangUp();
        }
    }

    private void dial(long now) {
        if (tcp != null && lastStatus != 0 && now - lastStatus > 3000 && now - lastDial > 3000) hangUp();
        if (tcp != null || now - lastDial < 150) return;
        lastDial = now;
        Socket s = new Socket();
        try {
            s.setTcpNoDelay(true);
            s.connect(new InetSocketAddress(target, Protocol.PORT), 200);
            tcp = s;
            lastHello = 0;
        } catch (IOException e) {
            try {
                s.close();
            } catch (IOException ignored) {
            }
        }
    }

    private void hangUp() {
        try {
            if (tcp != null) tcp.close();
        } catch (IOException ignored) {
        }
        tcp = null;
        have = 0;
    }

    /** The next packet, in `in` and `from`, without waiting long; -1 if there is none. */
    private int receive() {
        try {
            if (!usb) {
                DatagramPacket p = new DatagramPacket(in, in.length);
                socket.receive(p);
                from = p.getAddress();
                return p.getLength();
            }
            if (tcp == null) return -1;
            InputStream stream = tcp.getInputStream();
            while (stream.available() > 0) {
                int need = have < 2 ? 2 : 2 + (frame[0] & 255 | (frame[1] & 255) << 8);
                if (need > frame.length) {
                    hangUp();
                    return -1;
                }
                int n = stream.read(frame, have, need - have);
                if (n < 0) {
                    hangUp();
                    return -1;
                }
                have += n;
                if (have >= 2 && have == 2 + (frame[0] & 255 | (frame[1] & 255) << 8)) {
                    int length = have - 2;
                    System.arraycopy(frame, 2, in, 0, length);
                    have = 0;
                    from = target;
                    return length;
                }
            }
        } catch (IOException e) {
            if (usb) hangUp();
        }
        return -1;
    }

    /**
     * Returns the computers that answer, empty if none. Blocks for up to about 2 seconds.
     * Broadcasts first; if nobody answers (some routers block that), asks every address
     * of the local subnet.
     */
    static List<Computer> discover(InetAddress last) {
        List<Computer> found = new ArrayList<>();
        try (DatagramSocket socket = new DatagramSocket()) {
            socket.setBroadcast(true);
            byte[] ask = discoverPacket();
            byte[] in = new byte[512];
            for (int round = 0; round < 3 && found.isEmpty(); round++) {
                List<InetAddress> targets = broadcasts();
                if (last != null) targets.add(last);
                if (round > 0) targets.addAll(subnet());
                for (InetAddress a : targets) {
                    try {
                        socket.send(new DatagramPacket(ask, ask.length, a, Protocol.PORT));
                    } catch (IOException ignored) {
                    }
                }
                long end = System.nanoTime() + 400_000_000L;
                for (long left = 400; left > 0; left = (end - System.nanoTime()) / 1_000_000) {
                    socket.setSoTimeout((int) left);
                    DatagramPacket p = new DatagramPacket(in, in.length);
                    try {
                        socket.receive(p);
                    } catch (IOException e) {
                        break;
                    }
                    if (!Protocol.is(in, p.getLength(), Protocol.OFFER) || p.getLength() < Protocol.HEADER + Protocol.STATE) continue;
                    String name = name(in, p.getLength());
                    boolean known = false; // one computer may answer on Wi-Fi and on USB
                    for (Computer c : found) known |= c.name.equals(name);
                    if (!known) found.add(new Computer(name, p.getAddress()));
                    // someone answered: give the others only a moment more
                    end = Math.min(end, System.nanoTime() + 80_000_000L);
                }
            }
        } catch (IOException ignored) {
        }
        return found;
    }

    private static String name(byte[] p, int length) {
        return new String(p, Protocol.HEADER + Protocol.STATE, length - Protocol.HEADER - Protocol.STATE, Protocol.UTF8);
    }

    private static byte[] discoverPacket() {
        byte[] ask = new byte[Protocol.HEADER];
        Protocol.header(ask, Protocol.DISCOVER, 0);
        return ask;
    }

    private static List<InterfaceAddress> interfaces() {
        List<InterfaceAddress> out = new ArrayList<>();
        try {
            for (NetworkInterface n : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (n.isUp() && !n.isLoopback()) out.addAll(n.getInterfaceAddresses());
            }
        } catch (SocketException ignored) {
        }
        return out;
    }

    /** Wi-Fi, hotspot and USB tethering each have their own broadcast address. */
    private static List<InetAddress> broadcasts() {
        List<InetAddress> out = new ArrayList<>();
        try {
            out.add(InetAddress.getByName("255.255.255.255"));
        } catch (IOException ignored) {
        }
        for (InterfaceAddress a : interfaces()) {
            if (a.getBroadcast() != null) out.add(a.getBroadcast());
        }
        return out;
    }

    /** The /24 around each private address (never on mobile data's public or CGNAT ranges). */
    private static List<InetAddress> subnet() {
        List<InetAddress> out = new ArrayList<>();
        for (InterfaceAddress a : interfaces()) {
            InetAddress own = a.getAddress();
            if (!(own instanceof Inet4Address) || !own.isSiteLocalAddress() || a.getBroadcast() == null) continue;
            byte[] ip = own.getAddress();
            for (int i = 1; i < 255; i++) {
                ip[3] = (byte) i;
                try {
                    out.add(InetAddress.getByAddress(ip));
                } catch (IOException ignored) {
                }
            }
        }
        return out;
    }
}
