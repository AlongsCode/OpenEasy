import com.google.gson.Gson;
import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import org.apache.maven.model.io.xpp3.MavenXpp3Reader;
import org.apache.maven.repository.internal.MavenRepositorySystemUtils;
import org.eclipse.aether.ConfigurationProperties;
import org.eclipse.aether.DefaultRepositorySystemSession;
import org.eclipse.aether.RepositorySystem;
import org.eclipse.aether.artifact.Artifact;
import org.eclipse.aether.artifact.DefaultArtifact;
import org.eclipse.aether.collection.CollectRequest;
import org.eclipse.aether.connector.basic.BasicRepositoryConnectorFactory;
import org.eclipse.aether.graph.Dependency;
import org.eclipse.aether.repository.LocalRepository;
import org.eclipse.aether.repository.RemoteRepository;
import org.eclipse.aether.repository.RepositoryPolicy;
import org.eclipse.aether.resolution.ArtifactDescriptorRequest;
import org.eclipse.aether.resolution.ArtifactRequest;
import org.eclipse.aether.resolution.DependencyRequest;
import org.eclipse.aether.spi.connector.RepositoryConnectorFactory;
import org.eclipse.aether.spi.connector.transport.TransporterFactory;
import org.eclipse.aether.transport.file.FileTransporterFactory;
import org.eclipse.aether.transport.http.HttpTransporterFactory;
import org.eclipse.aether.util.filter.ScopeDependencyFilter;
import org.eclipse.aether.util.artifact.SubArtifact;
import org.eclipse.aether.util.graph.visitor.PreorderNodeListGenerator;
import org.eclipse.aether.util.repository.SimpleArtifactDescriptorPolicy;

/** Run Maven's dependency collector and conflict resolver without executing project plugins. */
@SuppressWarnings("deprecation")
class Resolver {
    private final RepositorySystem system;
    private final DefaultRepositorySystemSession session = MavenRepositorySystemUtils.newSession();
    private final List<RemoteRepository> repositories = new ArrayList<>();

    Resolver(File local, boolean offline, List<String> urls) {
        var locator = MavenRepositorySystemUtils.newServiceLocator();
        locator.addService(RepositoryConnectorFactory.class, BasicRepositoryConnectorFactory.class);
        locator.addService(TransporterFactory.class, FileTransporterFactory.class);
        locator.addService(TransporterFactory.class, HttpTransporterFactory.class);
        system = locator.getService(RepositorySystem.class);
        session.setLocalRepositoryManager(system.newLocalRepositoryManager(session, new LocalRepository(local)));
        session.setOffline(offline);
        for (String key : List.of("java.version", "java.vendor", "os.name", "os.arch", "os.version"))
            session.setSystemProperty(key, System.getProperty(key));
        session.setIgnoreArtifactDescriptorRepositories(true);
        session.setArtifactDescriptorPolicy(new SimpleArtifactDescriptorPolicy(false, false));
        session.setConfigProperty(ConfigurationProperties.CONNECT_TIMEOUT, 10000);
        session.setConfigProperty(ConfigurationProperties.REQUEST_TIMEOUT, 30000);
        for (String url : urls) {
            var builder = new RemoteRepository.Builder("oe-" + Integer.toHexString(url.hashCode()), "default", url);
            if (url.startsWith("https:"))
                builder.setPolicy(new RepositoryPolicy(true, RepositoryPolicy.UPDATE_POLICY_DAILY, RepositoryPolicy.CHECKSUM_POLICY_FAIL));
            repositories.add(builder.build());
        }
    }

    // Aether assumes "jar" for GAV and for POM dependencies with no explicit type.
    private Artifact detectPackaging(Artifact artifact) throws Exception {
        var request = new ArtifactRequest(new SubArtifact(artifact, "", "pom"), repositories, null);
        var file = system.resolveArtifact(session, request).getArtifact().getFile();
        try (var in = Files.newInputStream(file.toPath())) {
            String packaging = new MavenXpp3Reader().read(in, false).getPackaging();
            return "aar".equals(packaging) || "pom".equals(packaging)
                    ? new SubArtifact(artifact, "", packaging) : artifact;
        }
    }

    List<List<String>> resolve(List<String> coordinates) throws Exception {
        var request = new CollectRequest().setRepositories(repositories);
        for (String coordinate : coordinates) {
            String[] parts = coordinate.split("[:@]");
            Artifact root = new DefaultArtifact(parts[0], parts[1], parts.length == 4 ? parts[3] : "jar", parts[2]);
            if (parts.length == 3) root = detectPackaging(root);
            if (root.getExtension().equals("pom")) {
                var descriptor = system.readArtifactDescriptor(session, new ArtifactDescriptorRequest(root, repositories, null));
                descriptor.getManagedDependencies().forEach(request::addManagedDependency);
                descriptor.getDependencies().forEach(request::addDependency);
            } else {
                request.addDependency(new Dependency(root, "compile"));
            }
        }
        var graph = system.collectDependencies(session, request).getRoot();
        var nodes = new PreorderNodeListGenerator();
        graph.accept(nodes);
        for (var node : nodes.getNodes()) {
            Artifact a = node.getArtifact();
            if (!graph.getChildren().contains(node) && "jar".equals(a.getExtension()) && a.getClassifier().isEmpty())
                node.setArtifact(detectPackaging(a));
        }
        // Some Android POMs publish Gradle's api scope alongside compile and runtime.
        var filter = new ScopeDependencyFilter("provided", "test", "system", "import");
        var results = new ArrayList<List<String>>();
        for (var result : system.resolveDependencies(session, new DependencyRequest(graph, filter)).getArtifactResults()) {
            Artifact a = result.getArtifact();
            String ext = a.getExtension();
            if ("pom".equals(ext)) continue;
            if (!"aar".equals(ext) && !"jar".equals(ext))
                throw new IllegalArgumentException("Unsupported Android dependency " + a);
            String classifier = a.getClassifier().isEmpty() ? "" : ":" + a.getClassifier();
            String coord = a.getGroupId() + ":" + a.getArtifactId() + ":" + a.getVersion() + classifier + "@" + ext;
            results.add(List.of(coord, a.getFile().getAbsolutePath()));
        }
        return results;
    }

    public static void main(String[] args) {
        try {
            int end = 4 + Integer.parseInt(args[3]);
            var resolver = new Resolver(new File(args[1]), Boolean.parseBoolean(args[2]), Arrays.asList(args).subList(4, end));
            var results = resolver.resolve(Arrays.asList(args).subList(end, args.length));
            Files.writeString(Path.of(args[0]), new Gson().toJson(results));
        } catch (Exception error) {
            for (Throwable e = error; e != null; e = e.getCause()) System.err.println("Maven: " + e.getMessage());
            System.exit(1);
        }
    }
}
