"""Unit tests for the unified N-player jianghu launcher CLI."""
from pathlib import Path
import unittest

from jianghu import __main__ as launcher


class LauncherCliTest(unittest.TestCase):
    def test_default_is_single_player_unified_world(self):
        opts = launcher.parse_args([])
        self.assertEqual(opts.players, 1)
        self.assertFalse(opts.legacy_story)
        self.assertIsNone(opts.host_world)
        self.assertIsNone(opts.join_world)

    def test_two_lives_alias_sets_two_players(self):
        opts = launcher.parse_args(["--two-lives"])
        self.assertEqual(opts.players, 2)
        self.assertFalse(opts.legacy_story)

    def test_arbitrary_local_players(self):
        opts = launcher.parse_args(["--players", "5"])
        self.assertEqual(opts.players, 5)
        save_dir = Path("/tmp/world")
        profiles = [launcher.player_profile(save_dir, i) for i in range(5)]
        self.assertEqual(
            [p.name for p in profiles],
            ["guest.token", "partner.token", "player-3.token", "player-4.token", "player-5.token"],
        )

    def test_dedicated_server_allows_zero_players_and_wildcard_bind(self):
        opts = launcher.parse_args(["--host-world", "0.0.0.0", "--players", "0", "--world-port", "18888"])
        self.assertEqual(opts.host_world, "0.0.0.0")
        self.assertEqual(opts.players, 0)
        self.assertEqual(opts.world_port, 18888)
        self.assertEqual(launcher.connect_host_for(opts.host_world), "127.0.0.1")

    def test_join_world_accepts_public_ip_and_hostname(self):
        opts_ip = launcher.parse_args(["--join-world", "203.0.113.10", "--world-port", "17860"])
        self.assertEqual(opts_ip.join_world, "203.0.113.10")
        opts_dns = launcher.parse_args(["--join-world", "jianghu.example.com", "--profile-name", "yangguo"])
        self.assertEqual(opts_dns.join_world, "jianghu.example.com")
        self.assertEqual(opts_dns.profile_name, "yangguo")

    def test_zero_players_without_host_rejected(self):
        with self.assertRaises(SystemExit):
            launcher.parse_args(["--players", "0"])

    def test_legacy_story_flag_supported(self):
        opts = launcher.parse_args(["--legacy-story"])
        self.assertTrue(opts.legacy_story)
        self.assertEqual(opts.players, 1)


if __name__ == "__main__":
    unittest.main()
