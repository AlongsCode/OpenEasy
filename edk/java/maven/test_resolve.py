"""Exercise the actual Maven resolver against a local Android repository."""
from pathlib import Path
import tempfile
import unittest
import zipfile

from resolve import resolve


def dep(artifact, version="1", attributes=""):
    return (f"<dependency><groupId>demo</groupId><artifactId>{artifact}</artifactId>"
            f"<version>{version}</version>{attributes}</dependency>")


def publish(repo, name, packaging="jar", extra=""):
    folder = repo / "demo" / name / "1"
    folder.mkdir(parents=True)
    (folder / f"{name}-1.pom").write_text(
        f"<project><modelVersion>4.0.0</modelVersion><groupId>demo</groupId>"
        f"<artifactId>{name}</artifactId><version>1</version><packaging>{packaging}</packaging>"
        f"{extra}</project>", encoding="utf-8")
    if packaging != "pom":
        with zipfile.ZipFile(folder / f"{name}-1.{packaging}", "w") as archive:
            archive.writestr("META-INF/NOTICE", name)


class MavenTests(unittest.TestCase):
    def test_android_runtime_graph(self):
        with tempfile.TemporaryDirectory(prefix="本地 Maven ") as tmp:
            repo, cache = Path(tmp) / "repository", Path(tmp) / "cache"
            # Missing artifacts deliberately fail the test if selected.
            publish(repo, "bom", "pom", "<dependencyManagement><dependencies>" + dep("core")
                    + "</dependencies></dependencyManagement>")
            publish(repo, "app", "aar", "<dependencies>" + dep("feature", attributes="<type>aar</type>"
                    "<exclusions><exclusion><groupId>demo</groupId><artifactId>excluded</artifactId>"
                    "</exclusion></exclusions>") + dep("core", "2", "<scope>api</scope>")
                    + dep("test", attributes="<scope>test</scope>") + dep("optional", attributes="<optional>true</optional>")
                    + dep("provided", attributes="<scope>provided</scope>") + "</dependencies>")
            publish(repo, "feature", "aar", "<dependencies>" + dep("excluded")
                    + dep("core", "3", "<scope>runtime</scope>") + dep("inferred") + "</dependencies>")
            publish(repo, "inferred", "aar")
            publish(repo, "core")
            roots = ["demo:bom:1@pom", "demo:app:1"]
            graph = resolve(roots, repositories=[repo], cache=cache)
            self.assertCountEqual([name for name, _ in graph],
                                  ["demo:app:1@aar", "demo:core:1@jar", "demo:feature:1@aar", "demo:inferred:1@aar"])
            self.assertTrue(all(path.is_file() and path.is_relative_to(cache) for _, path in graph))
            uri = repo.as_uri()
            repo.rename(repo.with_name("removed"))
            self.assertEqual(graph, resolve(["demo:bom:1@pom", "demo:app:1@aar"],
                                            repositories=[uri], cache=cache, offline=True))


if __name__ == "__main__":
    unittest.main()
