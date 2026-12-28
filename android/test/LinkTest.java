package io.github.imaboli.voxcam;

import java.util.List;

/**
 * Runs the phone's networking against a running VoXCam.exe on the same network:
 *   javac -d /tmp/t app/src/main/java/io/github/imaboli/voxcam/{Protocol,Link}.java test/LinkTest.java
 *   java -cp /tmp/t io.github.imaboli.voxcam.LinkTest [seconds]
 * Prints each state change and sends a 500 Hz tone while live.
 */
public class LinkTest {
    public static void main(String[] args) throws Exception {
        List<Link.Computer> found = Link.discover(null);
        for (Link.Computer c : found) System.out.println("found " + c.name + " at " + c.address.getHostAddress());
        if (found.isEmpty()) System.exit(1);

        byte[] packet = new byte[Protocol.HEADER + Protocol.SAMPLES * 2];
        for (int i = 0; i < Protocol.SAMPLES; i++) {
            int v = (int) (12000 * Math.sin(2 * Math.PI * 500 * i / Protocol.RATE));
            packet[Protocol.HEADER + 2 * i] = (byte) v;
            packet[Protocol.HEADER + 2 * i + 1] = (byte) (v >> 8);
        }
        long seconds = args.length > 0 ? Long.parseLong(args[0]) : 3;
        // no address given: the session has to find the computer by itself
        try (Link link = new Link("Test phone", found.get(0).name, null, false)) {
            Link.State last = null;
            int step = 0;
            long start = System.currentTimeMillis(), next = start;
            while (System.currentTimeMillis() - start < seconds * 1000) {
                long now = System.currentTimeMillis();
                link.tick(now);
                // optional second argument: mute after 4 s, unmute after 7 s
                if (args.length > 1 && now - start >= 4000 && step == 0) {
                    link.set(Protocol.KEY_MUTE, 1);
                    link.set(Protocol.KEY_NOISE, 0);
                    step = 1;
                } else if (step == 1 && now - start >= 7000) {
                    link.set(Protocol.KEY_MUTE, 0);
                    step = 2;
                }
                link.audio(packet, now);
                if (link.state(now) != last) {
                    last = link.state(now);
                    System.out.println((now - start) + " ms " + last);
                }
                next += 10;
                Thread.sleep(Math.max(0, next - System.currentTimeMillis()));
            }
            System.out.println("noise " + link.get(Protocol.KEY_NOISE) + " boost " + link.get(Protocol.KEY_BOOST) + " loss " + link.loss());
        }
    }
}
