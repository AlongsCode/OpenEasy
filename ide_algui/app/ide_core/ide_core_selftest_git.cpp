#include "ide_core_selftest_common.hpp"
#include "ide_core/ide_diff_engine.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_git_hosting.hpp"
#include "ide_core/ide_git_service.hpp"

#include <cstdlib>

namespace easycore_ide::core_selftest {

void run_core_tests_git(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;

    // 1. Myers Diff 引擎：全同、增删、中文行内差异区间、多块单块撤回（保留 LF 与 CRLF）
    {
        const auto same = compute_text_diff("第一行\n第二行\n", "第一行\n第二行\n");
        ctx.req(same.identical && same.hunks.empty() && same.added_lines == 0 && same.removed_lines == 0,
                "Myers Diff: 相同文本无差异块");

        const std::string old_lf =
            ".版本 2\n"
            ".程序集 测试集\n"
            ".子程序 算和, 整数型\n"
            "返回 (甲 ＋ 乙)\n"
            "\n"
            ".子程序 尾部\n"
            "调试输出 (“旧文本”)\n";
        const std::string new_lf =
            ".版本 2\n"
            ".程序集 测试集\n"
            ".子程序 算和, 整数型\n"
            "返回 (甲 ＋ 乙 ＋ 1)\n"
            "调试输出 (“新增行”)\n"
            "\n"
            ".子程序 尾部\n"
            "调试输出 (“新文本”)\n";
        const auto doc = compute_text_diff(old_lf, new_lf);
        bool has_inline_span = false;
        for (const auto& r : doc.sbs_rows) {
            if (r.left_kind == DiffLineKind::Modified && !r.left_spans.empty() && !r.right_spans.empty()) {
                has_inline_span = true;
                break;
            }
        }
        const std::string rev0 = revert_diff_hunk(old_lf, new_lf, 0);
        const std::string rev_both = revert_diff_hunk(old_lf, rev0, 0);
        ctx.req(!doc.identical && doc.hunks.size() == 2 && doc.added_lines == 3 && doc.removed_lines == 2 &&
                    has_inline_span && rev0.find("返回 (甲 ＋ 乙)\n") != std::string::npos &&
                    rev0.find("调试输出 (“新文本”)") != std::string::npos && rev_both == old_lf,
                "Myers Diff: 多块中文行内高亮与单块精准撤回 (LF)");

        const std::string old_crlf = "行一\r\n旧行二\r\n行三\r\n";
        const std::string new_crlf = "行一\r\n新行二\r\n行三\r\n";
        const std::string rev_crlf = revert_diff_hunk(old_crlf, new_crlf, 0);
        ctx.req(rev_crlf == old_crlf, "Myers Diff: 单块撤回严格保留 CRLF 换行风格");
    }

    // 2. GitHub / Gitee 加密凭据存储（DPAPI 加密无明文落盘）+ 离线 Mock REST API 与 OAuth Device Flow
    {
        const fs::path store_path = ctx.tmp / "git_accounts_test.json";
        GitAccountStore st;
        st.github.username = "along-gh";
        st.github.display_name = "Along GH";
        st.github.email = "gh@example.com";
        st.github.token = "ghp_SUPER_SECRET_TEST_TOKEN_987654321";
        st.github.connected = true;
        st.gitee.username = "along-gt";
        st.gitee.display_name = "Along Gitee";
        st.gitee.email = "gt@example.com";
        st.gitee.token = "gitee_SECRET_TOKEN_123456789";
        st.gitee.connected = true;
        st.github_oauth_client_id = "Iv1.testclientid";

        std::string serr;
        const bool saved = save_git_accounts(st, &serr, fs_path_to_utf8(store_path));
        std::ifstream ifs(store_path, std::ios::binary);
        const std::string disk_raw((std::istreambuf_iterator<char>(ifs)), {});
        const auto loaded = load_git_accounts(fs_path_to_utf8(store_path));

        const auto gh_cred = resolve_git_credential_for_url(loaded, "https://github.com/AlongsCode/OpenEasy.git");
        const auto gt_cred = resolve_git_credential_for_url(loaded, "https://gitee.com/alongscode/openeasy.git");
        const auto un_cred = resolve_git_credential_for_url(loaded, "https://example.org/repo.git");

        bool no_plaintext = true;
#ifdef _WIN32
        no_plaintext = (disk_raw.find(st.github.token) == std::string::npos &&
                        disk_raw.find(st.gitee.token) == std::string::npos);
#endif
        ctx.req(saved && no_plaintext && loaded.github.connected && loaded.github.token == st.github.token &&
                    loaded.gitee.connected && loaded.gitee.token == st.gitee.token &&
                    loaded.github_oauth_client_id == st.github_oauth_client_id &&
                    gh_cred.valid() && gh_cred.token == st.github.token &&
                    gt_cred.valid() && gt_cred.token == st.gitee.token && !un_cred.valid(),
                "Git 托管凭据 DPAPI 加密落盘往返与 URL 自动凭据路由");

        int poll_step = 0;
        const GitHttpTransportFn mock_http = [&](const GitHttpRequest& req) -> GitHttpResponse {
            if (req.url == "https://api.github.com/user") {
                return {200, R"({"login":"along-gh","name":"Along","email":"gh@example.com"})", ""};
            }
            if (req.url.find("https://api.github.com/user/repos") == 0 && req.method == "GET") {
                return {200, R"([{"name":"demo-easy","full_name":"along-gh/demo-easy","description":"易镜示例","clone_url":"https://github.com/along-gh/demo-easy.git","html_url":"https://github.com/along-gh/demo-easy","default_branch":"main","private":false,"updated_at":"2026-12-28T08:00:00Z"}])", ""};
            }
            if (req.url == "https://api.github.com/user/repos" && req.method == "POST") {
                return {201, R"({"name":"new-app","full_name":"along-gh/new-app","clone_url":"https://github.com/along-gh/new-app.git","html_url":"https://github.com/along-gh/new-app","default_branch":"main","private":true})", ""};
            }
            if (req.url.find("https://gitee.com/api/v5/user?") == 0) {
                return {200, R"({"login":"along-gt","name":"阿龙","email":"gt@example.com"})", ""};
            }
            if (req.url.find("https://gitee.com/api/v5/user/repos") == 0 && req.method == "POST") {
                return {201, R"({"name":"new-app","full_name":"along-gt/new-app","html_url":"https://gitee.com/along-gt/new-app.git","default_branch":"master","private":true})", ""};
            }
            if (req.url == "https://github.com/login/device/code") {
                return {200, R"({"device_code":"dev_123","user_code":"ABCD-EFGH","verification_uri":"https://github.com/login/device","expires_in":900,"interval":5})", ""};
            }
            if (req.url == "https://github.com/login/oauth/access_token") {
                if (poll_step++ == 0) {
                    return {200, R"({"error":"authorization_pending"})", ""};
                }
                return {200, R"({"access_token":"gho_DEVICE_TOKEN_OK","token_type":"bearer"})", ""};
            }
            return {404, "not found", "404"};
        };

        GitHostAccount gh_acc, gt_acc;
        std::string herr;
        const bool v_gh = verify_git_host_token(GitHostKind::GitHub, "tok_gh", gh_acc, herr, mock_http);
        const bool v_gt = verify_git_host_token(GitHostKind::Gitee, "tok_gt", gt_acc, herr, mock_http);
        std::vector<GitRemoteRepo> gh_repos;
        const bool l_gh = list_git_host_repos(gh_acc, gh_repos, herr, mock_http);
        GitRemoteRepo created_gh, created_gt;
        const bool c_gh = create_git_host_repo(gh_acc, "new-app", "desc", true, created_gh, herr, mock_http);
        const bool c_gt = create_git_host_repo(gt_acc, "new-app", "desc", true, created_gt, herr, mock_http);

        const auto df = start_github_device_flow("Iv1.test", mock_http);
        std::string oauth_tok;
        bool pend1 = false, pend2 = false;
        const bool p1 = poll_github_device_token("Iv1.test", df.device_code, oauth_tok, pend1, herr, mock_http);
        const bool p2 = poll_github_device_token("Iv1.test", df.device_code, oauth_tok, pend2, herr, mock_http);

        ctx.req(v_gh && gh_acc.username == "along-gh" && v_gt && gt_acc.username == "along-gt" &&
                    l_gh && gh_repos.size() == 1 && gh_repos[0].name == "demo-easy" &&
                    c_gh && created_gh.clone_url == "https://github.com/along-gh/new-app.git" &&
                    c_gt && created_gt.clone_url == "https://gitee.com/along-gt/new-app.git" &&
                    df.ok && df.user_code == "ABCD-EFGH" && !p1 && pend1 && p2 && !pend2 &&
                    oauth_tok == "gho_DEVICE_TOKEN_OK",
                "GitHub & Gitee 令牌校验/仓库枚举/建仓与 GitHub OAuth Device Flow");
    }

    // 3. 真实本地 Git 仓库集成回归（初始化/.gitignore/提交/状态/差异回滚/分支/历史恢复/双远程一键双推）
    try {
        std::string git_exe, git_ver;
        if (probe_git_version(git_exe, git_ver)) {
            const fs::path repo_dir = ctx.tmp / "git_e2e_repo";
            const fs::path bare_gh = ctx.tmp / "bare_github.git";
            const fs::path bare_gt = ctx.tmp / "bare_gitee.git";
            const fs::path main_ez = repo_dir / utf8_to_fs_path("主程序.ez");
            std::error_code ec;
            fs::create_directories(repo_dir, ec);
            fs::create_directories(bare_gh, ec);
            fs::create_directories(bare_gt, ec);

            const auto init_r = git_init_repo(fs_path_to_utf8(repo_dir), true, "main");
            const auto id_r = git_set_identity(fs_path_to_utf8(repo_dir), false, "易镜自检", "test@openeasy.dev");
            write_test_file(main_ez, ".版本 2\n.程序集 主程序\n调试输出 (“v1”)\n");
            const auto stg_r = git_stage_all(fs_path_to_utf8(repo_dir));
            const auto cm1_r = git_commit(fs_path_to_utf8(repo_dir), "首次提交：主程序 v1");

            // 修改并检查状态、HEAD 原文读取与单文件丢弃回滚
            write_test_file(main_ez, ".版本 2\n.程序集 主程序\n调试输出 (“v2 改动”)\n");
            const auto st_mod = git_query_status(fs_path_to_utf8(repo_dir));
            std::string head_content;
            const bool show_ok = git_show_file_at_ref(fs_path_to_utf8(repo_dir), "HEAD", "主程序.ez", head_content);
            const auto disc_r = git_discard_file(fs_path_to_utf8(repo_dir), "主程序.ez", false);
            const auto st_clean = git_query_status(fs_path_to_utf8(repo_dir));

            // 第二次提交并测试历史版本恢复
            write_test_file(main_ez, ".版本 2\n.程序集 主程序\n调试输出 (“v2 正式”)\n");
            (void)git_stage_all(fs_path_to_utf8(repo_dir));
            const auto cm2_r = git_commit(fs_path_to_utf8(repo_dir), "升级到 v2");
            const auto commits = git_list_commits(fs_path_to_utf8(repo_dir), 10);
            const auto cfiles = commits.empty() ? std::vector<GitCommitFile>{}
                                                : git_commit_files(fs_path_to_utf8(repo_dir), commits.front().hash);
            bool restore_ok = false;
            if (commits.size() >= 2) {
                const auto rr = git_restore_file_from_commit(fs_path_to_utf8(repo_dir), commits[1].hash, "主程序.ez");
                std::ifstream rf(main_ez, std::ios::binary);
                const std::string after_restore((std::istreambuf_iterator<char>(rf)), {});
                restore_ok = rr.ok && after_restore.find("v1") != std::string::npos;
                (void)git_discard_file(fs_path_to_utf8(repo_dir), "主程序.ez", false);
            }

            // 分支创建与切换
            const auto br_r = git_create_branch(fs_path_to_utf8(repo_dir), "feat/test", true);
            const auto branches = git_list_branches(fs_path_to_utf8(repo_dir));
            const auto back_r = git_checkout_branch(fs_path_to_utf8(repo_dir), "main");

            // 双远程本地裸仓库一键双推
            int32_t brc1 = -1, brc2 = -1;
            const std::string bare_gh_s = fs_path_to_utf8(bare_gh);
            const std::string bare_gt_s = fs_path_to_utf8(bare_gt);
            const char* bare_argv[] = {"init", "--bare", nullptr};
            (void)ec_process_run_capture(git_exe.c_str(), bare_argv, bare_gh_s.c_str(), nullptr, nullptr, &brc1);
            (void)ec_process_run_capture(git_exe.c_str(), bare_argv, bare_gt_s.c_str(), nullptr, nullptr, &brc2);
            const auto rem1 = git_set_remote(fs_path_to_utf8(repo_dir), "origin", bare_gh_s);
            const auto rem2 = git_set_remote(fs_path_to_utf8(repo_dir), "gitee", bare_gt_s);
            const auto dual = git_push_all_remotes(
                fs_path_to_utf8(repo_dir), "main", [](std::string_view) { return GitAuthCredential{}; });

            const bool git_e2e_ok =
                init_r.ok && fs::exists(repo_dir / ".gitignore", ec) && id_r.ok && stg_r.ok && cm1_r.ok &&
                st_mod.is_repo && st_mod.branch == "main" && st_mod.files.size() == 1 &&
                show_ok && head_content.find("v1") != std::string::npos &&
                disc_r.ok && st_clean.files.empty() && cm2_r.ok &&
                commits.size() >= 2 && !cfiles.empty() && restore_ok &&
                br_r.ok && branches.size() >= 2 && back_r.ok &&
                brc1 == 0 && brc2 == 0 && rem1.ok && rem2.ok && dual.ok;
            if (!git_e2e_ok) {
                std::printf("  [diag git e2e] init=%d id=%d stg=%d cm1=%d(%s) mod=%d(br=%s,n=%zu) show=%d disc=%d clean=%zu cm2=%d commits=%zu cfiles=%zu rest=%d br=%d(%zu) back=%d brc=%d/%d rem=%d/%d dual=%d(%s)\n",
                            init_r.ok, id_r.ok, stg_r.ok, cm1_r.ok, cm1_r.error.c_str(),
                            st_mod.is_repo, st_mod.branch.c_str(), st_mod.files.size(),
                            show_ok, disc_r.ok, st_clean.files.size(), cm2_r.ok,
                            commits.size(), cfiles.size(), restore_ok, br_r.ok, branches.size(), back_r.ok,
                            brc1, brc2, rem1.ok, rem2.ok, dual.ok, dual.error.c_str());
            }
            ctx.req(git_e2e_ok,
                    "本地 Git 完整流程（初始化/提交/HEAD读取/回滚/历史还原/分支/双远程一键双推）");

            // 3b. 真实合并冲突检测、三方版本读取、保留双方/单边解决、中止合并与指定 Commit SHA 检出
            {
                const std::string repo_s = fs_path_to_utf8(repo_dir);
                const std::string base_sha = git_query_status(repo_s).head_commit;
                // 创建分支并制造同一行冲突
                const auto c_br = git_create_branch(repo_s, "feat/conflict-branch", true);
                write_test_file(main_ez, ".版本 2\n.程序集 主程序\n调试输出 (“远程分支改动”)\n");
                (void)git_stage_all(repo_s);
                const auto c_cm1 = git_commit(repo_s, "分支修改同行");

                (void)git_checkout_branch(repo_s, "main");
                write_test_file(main_ez, ".版本 2\n.程序集 主程序\n调试输出 (“本地主干改动”)\n");
                (void)git_stage_all(repo_s);
                const auto c_cm2 = git_commit(repo_s, "主干修改同行");

                // 触发真实合并冲突
                int32_t mrc1 = 0;
                const char* merge_argv[] = {"merge", "feat/conflict-branch", nullptr};
                (void)ec_process_run_capture(git_exe.c_str(), merge_argv, repo_s.c_str(), nullptr, nullptr, &mrc1);

                const auto st_conf = git_query_status(repo_s);
                std::string c_base, c_ours, c_theirs;
                const bool read_conf_ok = git_read_conflict_versions(repo_s, "主程序.ez", c_base, c_ours, c_theirs);
                const auto res_both = git_resolve_conflict_both(repo_s, "主程序.ez");
                std::string after_both;
                {
                    std::ifstream rf(main_ez, std::ios::binary);
                    after_both.assign((std::istreambuf_iterator<char>(rf)), {});
                }
                const auto st_after_both = git_query_status(repo_s);
                const auto abort_r = git_abort_merge(repo_s);
                const auto st_after_abort = git_query_status(repo_s);

                // 二次触发冲突并测试采用远程(Theirs) + 检出锁定 Commit SHA
                int32_t mrc2 = 0;
                (void)ec_process_run_capture(git_exe.c_str(), merge_argv, repo_s.c_str(), nullptr, nullptr, &mrc2);
                const auto res_theirs = git_resolve_conflict_side(repo_s, "主程序.ez", true);
                std::string after_theirs;
                {
                    std::ifstream rf(main_ez, std::ios::binary);
                    after_theirs.assign((std::istreambuf_iterator<char>(rf)), {});
                }
                const auto abort_r2 = git_abort_merge(repo_s);
                const auto lock_co = git_checkout_commit_branch(repo_s, base_sha, "registry-lock-test");
                const auto st_locked = git_query_status(repo_s);

                const bool conflict_ok =
                    c_br.ok && c_cm1.ok && c_cm2.ok && mrc1 != 0 &&
                    st_conf.merge_in_progress && st_conf.conflict_count == 1 && st_conf.head_commit.size() == 40 &&
                    read_conf_ok && c_ours.find("本地主干改动") != std::string::npos &&
                    c_theirs.find("远程分支改动") != std::string::npos &&
                    res_both.ok && after_both.find("<<<<<<<") == std::string::npos &&
                    after_both.find("本地主干改动") != std::string::npos &&
                    after_both.find("远程分支改动") != std::string::npos &&
                    st_after_both.conflict_count == 0 &&
                    abort_r.ok && !st_after_abort.merge_in_progress &&
                    mrc2 != 0 && res_theirs.ok &&
                    after_theirs.find("远程分支改动") != std::string::npos &&
                    after_theirs.find("本地主干改动") == std::string::npos &&
                    abort_r2.ok && lock_co.ok && st_locked.head_commit == base_sha;
                if (!conflict_ok) {
                    std::printf("  [diag git conflict] mrc1=%d merge=%d conf=%d sha=%zu read=%d both=%d conf_after=%d abort=%d/%d theirs=%d lock=%d(%s==%s)\n",
                                mrc1, st_conf.merge_in_progress, st_conf.conflict_count, st_conf.head_commit.size(),
                                read_conf_ok, res_both.ok, st_after_both.conflict_count,
                                abort_r.ok, st_after_abort.merge_in_progress, res_theirs.ok,
                                lock_co.ok, st_locked.head_commit.c_str(), base_sha.c_str());
                }
                ctx.req(conflict_ok,
                        "Git 冲突检测/三方版本读取/保留双方与单边解决/中止合并/锁定 Commit 检出");
            }
        } else {
            ctx.req(true, "本地 Git 环境未安装（跳过本地 Git CLI 集成测试）");
        }
    } catch (const std::exception& e) {
        std::printf("  [diag git e2e exception] %s\n", e.what());
        ctx.req(false, "本地 Git 完整流程（发生异常）");
    }

    // 3c. 社区包管理注册表：SHA-256 校验、清单版本合并、自动 Fork+PR 提交流程与本地索引读取
    {
        const fs::path sha_file = ctx.tmp / "sha256_vector.bin";
        write_test_file(sha_file, "abc");
        std::string hex;
        uint64_t fsz = 0;
        std::string serr;
        const bool sha_ok = compute_file_sha256_hex(fs_path_to_utf8(sha_file), hex, fsz, serr);
        const bool id_ok = (sanitize_registry_pkg_id("My_HTTP.Mod v2!") == "my_http-mod-v2");

        GitRegistrySubmission v1;
        v1.id = "demo-mod";
        v1.display_name = "示例模块";
        v1.kind = "compiled-module";
        v1.version = "1.0.0";
        v1.description = "第一版";
        v1.license = "MIT";
        v1.category = "模块";
        v1.repo_url = "https://github.com/along-gh/demo-mod";
        v1.owner = "along-gh";
        v1.commit_sha = "0123456789abcdef0123456789abcdef01234567";
        v1.entry_path = "dist/demo.ec";
        v1.artifact_url = "https://github.com/along-gh/demo-mod/releases/download/v1.0.0/demo.ec";
        v1.artifact_sha256 = hex;
        v1.artifact_size = fsz;

        const std::string m1 = build_registry_manifest_json(v1);
        GitRegistrySubmission v2 = v1;
        v2.version = "1.1.0";
        v2.description = "第二版更新";
        v2.commit_sha = "fedcba9876543210fedcba9876543210fedcba98";
        v2.skill_url = derive_immutable_raw_url("https://gitee.com/along-gh/demo-mod.git", v2.commit_sha, "SKILL.md");
        v2.skill_sha256 = hex;
        const std::string m2 = build_registry_manifest_json(v2, m1);

        // 本地 SKILL.md 安装与路径推导测试
        const fs::path src_skill = ctx.tmp / "SKILL.md";
        const fs::path fake_cfg  = ctx.tmp / "fake_ai_cfg";
        write_test_file(src_skill, "---\nname: mod-demo-mod\ndescription: demo\n---\n# Demo\n");
        std::string installed_sk, sk_err;
        const bool sk_local_ok = install_local_skill_md(
            fs_path_to_utf8(src_skill), "mod-demo-mod", installed_sk, sk_err, fs_path_to_utf8(fake_cfg));
        const bool raw_url_ok = (v2.skill_url ==
            "https://gitee.com/along-gh/demo-mod/raw/fedcba9876543210fedcba9876543210fedcba98/SKILL.md");

        bool saw_fork = false, saw_put = false, saw_pr = false;
        const GitHttpTransportFn mock_reg = [&](const GitHttpRequest& req) -> GitHttpResponse {
            if (req.method == "GET" && req.url == "https://api.github.com/repos/AlongsCode/OpenEasy-Registry") {
                return {200, R"({"default_branch":"main"})", ""};
            }
            if (req.method == "GET" && req.url.find("/contents/packages/modules/along-gh--demo-mod.json") != std::string::npos) {
                return {404, R"({"message":"Not Found"})", ""};
            }
            if (req.method == "POST" && req.url == "https://api.github.com/repos/AlongsCode/OpenEasy-Registry/forks") {
                saw_fork = true;
                return {202, R"({"name":"OpenEasy-Registry"})", ""};
            }
            if (req.method == "POST" && req.url == "https://api.github.com/repos/along-gh/OpenEasy-Registry/merge-upstream") {
                return {200, R"({"message":"Successfully fetched and fast-forwarded"})", ""};
            }
            if (req.method == "GET" && req.url == "https://api.github.com/repos/along-gh/OpenEasy-Registry/git/ref/heads/main") {
                return {200, R"({"object":{"sha":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}})", ""};
            }
            if (req.method == "POST" && req.url == "https://api.github.com/repos/along-gh/OpenEasy-Registry/git/refs") {
                return {201, R"({"ref":"refs/heads/submit-test"})", ""};
            }
            if (req.method == "PUT" && req.url.find("https://api.github.com/repos/along-gh/OpenEasy-Registry/contents/packages/modules/along-gh--demo-mod.json") == 0) {
                saw_put = true;
                return {201, R"({"content":{"sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"}})", ""};
            }
            if (req.method == "POST" && req.url == "https://api.github.com/repos/AlongsCode/OpenEasy-Registry/pulls") {
                saw_pr = true;
                return {201, R"({"html_url":"https://github.com/AlongsCode/OpenEasy-Registry/pull/42"})", ""};
            }
            return {404, R"({"message":"unexpected mock route"})", "404"};
        };

        GitHostAccount dev_acc;
        dev_acc.kind = GitHostKind::GitHub;
        dev_acc.username = "along-gh";
        dev_acc.token = "ghp_mock_token";
        dev_acc.connected = true;
        std::string pr_url, pr_err;
        const bool pr_ok = submit_registry_pr(dev_acc, v2, pr_url, pr_err, mock_reg);

        // 本地回退社区索引解析测试
        const fs::path local_idx = ctx.tmp / "community-index-test.json";
        write_test_file(local_idx, R"({"schema":1,"packages":[{"id":"demo-mod","display_name":"示例模块","kind":"compiled-module","version":"1.1.0","author":"along-gh","owner":"along-gh","repo_url":"https://github.com/along-gh/demo-mod","commit_sha":"fedcba9876543210fedcba9876543210fedcba98","artifact_url":"https://example.com/demo.ec","artifact_sha256":"BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD","artifact_size":3}]})");
        std::vector<CommunityRegistryEntry> entries;
        std::string src_used, idx_err;
        const GitHttpTransportFn fail_net = [](const GitHttpRequest&) -> GitHttpResponse {
            return {503, "", "offline"};
        };
        const bool idx_ok = fetch_community_registry_index(
            true, fs_path_to_utf8(local_idx), entries, src_used, idx_err, fail_net);

        ctx.req(sha_ok && hex == "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD" && fsz == 3 &&
                    id_ok && raw_url_ok && sk_local_ok && fs::exists(utf8_to_fs_path(installed_sk)) &&
                    m2.find("\"1.0.0\"") != std::string::npos && m2.find("\"1.1.0\"") != std::string::npos &&
                    m2.find("\"skill_url\"") != std::string::npos &&
                    m2.find("\"latest\": \"1.1.0\"") != std::string::npos &&
                    pr_ok && saw_fork && saw_put && saw_pr &&
                    pr_url == "https://github.com/AlongsCode/OpenEasy-Registry/pull/42" &&
                    idx_ok && entries.size() == 1 && entries[0].id == "demo-mod" && entries[0].artifact_size == 3,
                "社区注册表 SHA-256 摘要/多版本清单合并/Fork 自动提 PR/本地索引回退与 AI 技能安装");
    }

    // 4. Easy 目录工程保存孤儿 .ez 清理回归（重命名/合并拆分文件后不再残留重名定义）
    try {
        IdeProjectDoc doc;
        CoreLibraryMeta cm;
        cm.name = "系统核心支持库";
        cm.guid = edk::abi::kErtLibraryGuid;
        const bool created = create_new_project(ProjectTemplateKind::WinConsole, "孤儿清理测试", cm, doc);
        const fs::path proj_dir = ctx.tmp / "ez_orphan_cleanup";
        const fs::path manifest = proj_dir / utf8_to_fs_path("孤儿清理测试.eproj");
        const fs::path orphan_ez = proj_dir / "src" / utf8_to_fs_path("旧残留程序集.ez");
        write_test_file(orphan_ez, ".版本 2\n.程序集 旧残留程序集\n.子程序 冲突子程序\n");
        std::string err;
        EzSaveOptions opts;
        const bool saved = created && save_project_as_ez_dir(doc, ctx.sdk, manifest, opts, err);
        std::error_code ec;
        ctx.req(saved && !fs::exists(orphan_ez, ec) && fs::exists(manifest, ec),
                "save_project_as_ez_dir 自动清理源码目录内孤儿残留 .ez 文件");
    } catch (const std::exception& e) {
        std::printf("  [diag orphan exception] %s\n", e.what());
        ctx.req(false, "save_project_as_ez_dir 自动清理孤儿残留 .ez 文件（发生异常）");
    }
}

} // namespace easycore_ide::core_selftest
