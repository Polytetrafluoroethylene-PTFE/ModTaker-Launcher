public class Probe {
    public static void main(String[] args) {
        System.out.println("cwd=" + System.getProperty("user.dir"));
        System.out.println("args=" + String.join("|", args));
        System.err.println("stderr-line");
        System.out.flush();
        System.err.flush();
        if (args.length > 0 && args[0].equals("exit7")) {
            System.exit(7);
        }
    }
}
