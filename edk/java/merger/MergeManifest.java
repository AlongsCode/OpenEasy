import com.android.manifmerger.ManifestMerger2;
import com.android.manifmerger.ManifestMerger2.Invoker.Feature;
import com.android.manifmerger.ManifestSystemProperty;
import com.android.manifmerger.MergingReport;
import com.android.utils.StdLogger;
import com.google.gson.Gson;

import java.io.File;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;

/** Host-side adapter to the Android build tools. No merger classes are shipped in the APK. */
public final class MergeManifest {
    private record Inputs(String applicationId, String minSdk, String targetSdk, String[] overlays, String[] libraries,
                          Map<String, Object> placeholders) {}

    public static void main(String[] args) throws Exception {
        var input = new Gson().fromJson(new InputStreamReader(System.in, StandardCharsets.UTF_8), Inputs.class);
        var logger = new StdLogger(StdLogger.Level.WARNING);
        var merger = ManifestMerger2.newMerger(new File("OpenEasyManifest.xml"), logger,
                        ManifestMerger2.MergeType.APPLICATION)
                .setOverride(ManifestSystemProperty.Document.PACKAGE, input.applicationId())
                .setOverride(ManifestSystemProperty.UsesSdk.MIN_SDK_VERSION, input.minSdk())
                .setOverride(ManifestSystemProperty.UsesSdk.TARGET_SDK_VERSION, input.targetSdk())
                .setPlaceHolderValues(input.placeholders())
                // Do not infer additional permissions from older libraries' target SDKs.
                .withFeatures(Feature.REMOVE_TOOLS_DECLARATIONS, Feature.NO_IMPLICIT_PERMISSION_ADDITION);
        for (String path : input.overlays()) merger.addFlavorAndBuildTypeManifest(new File(path));
        for (String path : input.libraries()) merger.addLibraryManifest(new File(path));

        var report = merger.merge();
        report.log(logger);
        if (report.getResult().isError()) System.exit(1);
        Files.writeString(Path.of("AndroidManifest.xml"),
                report.getMergedDocument(MergingReport.MergedManifestKind.MERGED));
    }
}
