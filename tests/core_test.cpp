// The parts without a window: aspect modes, track labels, mpv's track-list, times.
#include "kitlayout.h"
#include "updater.h"
#include "songlayout.h"
#include "artph.h"
#include "bookcover.h"
#include "textwrap.h"
#include "artbackdrop.h"
#include "viznative.h"
#include "slider.h"
#include "filesave.h"
#include "writequeue.h"	// the durable writer's one-slot queue
#include "aspect.h"
#include "battery.h"
#include "idlesleep.h"
#include "lidtrigger.h"
#include "lidsleep.h"
#include "comicinfo.h"
#include "cbz.h"
#include "pagebook.h"
#include "bookcoverfile.h"
#include "textdoc.h"
#include "epub.h"
#include "textsource.h"
#include "dlqueue.h"
#include "tagtext.h"
#include "discovery.h"
#include "doh.h"
#include "cbzwrite.h"
#include "browser.h"
#include "challenge.h"
#include "crashlog.h"
#include "durations.h"
#include "mediacache.h"
#include "mediaindex.h"
#include "mediatags.h"
#include "codepages.h"
#include "durprobe.h"
extern "C"
{
#include <libavutil/log.h>
}
#include "eq.h"
#include "format.h"
#include "ftplist.h"
#include "history.h"
#include "sleeptimer.h"
#include "htmldoc.h"
#include "photo.h"
#include "picsubs.h"
#include "png.h"
#include <zlib.h>
#include "update.h"
#include "backlight.h"
#include "playlist.h"
#include "playlists.h"
#include "previewpane.h"
#include "keyboard.h"
#include "manga_names.h"
#include "mangaservers.h"
#include "mangastore.h"
#include "mangalocal.h"
#include "manganetfolders.h"
#include "manga_ui_logic.h"
#include "mangafilters.h"
#include "mangaremote.h"
#include "mangarepo.h"
#include "mangaseriescache.h"
#include "netpath.h"
#include "opds.h"
#include "catalogs.h"
#include "paged.h"
#include "pagedecode.h"
#include "pagecache.h"
#include "readerfetchplan.h"
#include "secret.h"
#include "servers.h"
#include "sidecar.h"
#include "soundfx.h"
#include "resume.h"
#include "picturelook.h"
#include "bookplace.h"
#include "session.h"
#include "settings.h"
#include "stickscroll.h"
#include "scroller.h"
#include "lrucache.h"
#include "volumestep.h"
#include "theme.h"
#include "strip.h"
#include "tarx.h"
#include "tracks.h"
#include "json.h"
#include "suwayomi.h"
#include "imagesize.h"
#include "vizcache.h"
#include "bands.h"
#include "mangajava.h"
#include "webauth.h"
#include "webmedia.h"
#include "webpath.h"
#include "webstate.h"
#include "treecopy.h"
#include "xfergroup.h"
#include <dirent.h>
#include <sys/time.h>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <unistd.h>
#include <climits>
#include <functional>
#include <map>
#include <random>
#include "videocache.h"
#include "videoframe.h"
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace bp;

static int failures = 0;
#define CHECK_EQ(a, b) \
	do { auto va = (a); auto vb = (b); \
		if (!(va == vb)) { failures++; fprintf(stderr, "%s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b); } } while (0)

static void testAspect()
{
	CHECK_EQ(nextAspect(AspectMode::Fit), AspectMode::Fill);
	CHECK_EQ(nextAspect(AspectMode::Fill), AspectMode::Stretch);
	CHECK_EQ(nextAspect(AspectMode::Stretch), AspectMode::Fit);
	AspectMode m = AspectMode::Fit;
	CHECK_EQ(parseAspect("stretch", m), true);
	CHECK_EQ(m, AspectMode::Stretch);
	CHECK_EQ(parseAspect("zoom", m), false);
	CHECK_EQ(m, AspectMode::Stretch);

	// every mode sets the same properties, so switching never leaves one behind
	auto props = [](AspectMode a) {
		std::map<std::string, std::string> out;
		for (auto& p : aspectProperties(a)) out[p.first] = p.second;
		return out;
	};
	auto fit = props(AspectMode::Fit), fill = props(AspectMode::Fill), stretch = props(AspectMode::Stretch);
	CHECK_EQ(fit.size(), fill.size());
	CHECK_EQ(fit.size(), stretch.size());
	CHECK_EQ(fit["keepaspect"], std::string("yes"));
	CHECK_EQ(fit["panscan"], std::string("0.0"));
	CHECK_EQ(fill["keepaspect"], std::string("yes"));
	CHECK_EQ(fill["panscan"], std::string("1.0"));
	CHECK_EQ(stretch["keepaspect"], std::string("no"));
}

static void testTime()
{
	CHECK_EQ(formatTime(0), std::string("0:00"));
	CHECK_EQ(formatTime(75.9), std::string("1:15"));
	CHECK_EQ(formatTime(3725), std::string("1:02:05"));
	CHECK_EQ(formatTime(-1), std::string("--:--"));
}

// the file lists' durations: the cache (keys, cap, -1 kept), the notes, and the probe on files that aren't what they say
static void testDurations()
{
	// a file rewritten (another size or mtime) is another key
	CHECK_EQ(durationKey("/a.mp3", 10, 5) == durationKey("/a.mp3", 11, 5), false);
	CHECK_EQ(durationKey("/a.mp3", 10, 5) == durationKey("/a.mp3", 10, 6), false);
	CHECK_EQ(durationKey("/a.mp3", 10, 5) == durationKey("/a.mp3", 10, 5), true);
	DurationCache c(3);
	double d = 0;
	CHECK_EQ(c.find("a", d), false);
	c.put("a", 1);
	c.put("b", -1);	// a known "none" is kept, never probed again
	c.put("c", 3);
	CHECK_EQ(c.find("b", d), true);
	CHECK_EQ(d, -1.0);
	CHECK_EQ(c.find("a", d), true);	// a, then b: c is the least recently used
	c.put("d", 4);
	CHECK_EQ(c.size(), (size_t)3);
	CHECK_EQ(c.find("c", d), false);
	CHECK_EQ(c.find("a", d) && d == 1, true);
	c.put("a", 2);	// replaced, not added
	CHECK_EQ(c.size(), (size_t)3);
	CHECK_EQ(c.find("a", d) && d == 2, true);
	DurationCache big(5000);
	for (int i = 0; i < 6000; i++) big.put(std::to_string(i), i);
	CHECK_EQ(big.size(), (size_t)5000);
	CHECK_EQ(big.find("0", d), false);
	CHECK_EQ(big.find("5999", d), true);

	CHECK_EQ(saneDuration(214.5), 214.5);
	CHECK_EQ(saneDuration(0), -1.0);
	CHECK_EQ(saneDuration(-3), -1.0);
	CHECK_EQ(saneDuration(NAN), -1.0);
	CHECK_EQ(saneDuration(INFINITY), -1.0);
	CHECK_EQ(saneDuration(9e9), -1.0);
	CHECK_EQ(saneDuration(268435, 16000), -1.0);	// 16 KB "lasting" three days: a header that lies
	CHECK_EQ(saneDuration(214, 3500000), 214.0);

	const std::string DOT = " \xC2\xB7 ";
	CHECK_EQ(fileNote("", 214, 3670016), "3:34" + DOT + "3.5 MB");
	CHECK_EQ(fileNote("at 12:03", 6300, 1288490188), "at 12:03 / 1:45:00" + DOT + "1.2 GB");
	CHECK_EQ(fileNote("at 0:42", -1, 14575206), "at 0:42" + DOT + "13.9 MB");
	CHECK_EQ(fileNote("", -1, 1536), std::string("1.5 KB"));
	CHECK_EQ(fileNote("", 59.9, -1), std::string("0:59"));
	CHECK_EQ(fileNote("", -1, -1), std::string());

	// the probe: a real (if tiny) file, then ones that aren't: -1 each, fast, no crash, and cached
	char dir[] = "/tmp/bp-dur-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	int level = av_log_get_level();
	av_log_set_level(AV_LOG_QUIET);	// (what libavformat says of each broken file)
	std::string D = dir;
	auto write = [&](const std::string& name, const std::string& bytes) {
		std::ofstream(D + "/" + name, std::ios::binary) << bytes;
		return D + "/" + name;
	};
	auto le = [](uint32_t v, int n) { std::string s; for (int i = 0; i < n; i++) s += char((v >> (8 * i)) & 0xff); return s; };
	// 2 s of 8 kHz mono 16-bit silence
	std::string pcm(32000, '\0');
	std::string wav = "RIFF" + le(36 + pcm.size(), 4) + "WAVEfmt " + le(16, 4) + le(1, 2) + le(1, 2) + le(8000, 4) + le(16000, 4) + le(2, 2) + le(16, 2)
		+ "data" + le(pcm.size(), 4) + pcm;
	std::mt19937 rng(7);
	std::string noise(256 * 1024, '\0');
	for (auto& ch : noise) ch = (char)(rng() & 0xff);
	// an ID3v2 tag that claims 100 MB, then nothing; an EBML header with absurd sizes; a WAV cut short claiming 4 GB
	std::string id3 = std::string("ID3\x04\x00\x00", 6) + std::string("\x7f\x7f\x7f\x7f", 4) + "TIT2";
	std::string ebml = std::string("\x1a\x45\xdf\xa3\x01\xff\xff\xff\xff\xff\xff\xff", 12) + std::string("\x18\x53\x80\x67\xff", 5) + noise.substr(0, 4096);
	std::string cut = wav.substr(0, 40) + le(0xffffffffu, 4) + pcm.substr(0, 100);
	// want: seconds, or -1 none
	// a CBR MP3 with no Xing frame (200 silent 128 kb/s frames of 417 bytes): its length from its bitrate
	std::string cbr;
	for (int i = 0; i < 200; i++) cbr += std::string("\xff\xfb\x90\x64", 4) + std::string(413, '\0');
	struct Case { std::string name, bytes; double want; };
	std::vector<Case> cases = {
		{"ok.wav", wav, 2},
		{"cbr.mp3", cbr, 200 * 417 * 8 / 128000.0},
		{"empty.mp3", "", -1},
		{"noise.mkv", noise, -1},
		{"noise.mp3", noise, -1},
		{"tag-only.mp3", id3, -1},
		{"broken.mkv", ebml, -1},
		{"cut.wav", cut, -1},
		{"truncated.mp3", noise.substr(0, 3), -1},
	};
	for (auto& k : cases)
	{
		std::string path = write(k.name, k.bytes);
		auto t0 = std::chrono::steady_clock::now();
		double secs = probeDuration(path);
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		if (k.want > 0 ? std::fabs(secs - k.want) > 0.001 : secs != -1)
		{
			failures++;
			fprintf(stderr, "probeDuration(%s) = %.3f\n", k.name.c_str(), secs);
		}
		if (ms > 2500)
		{
			failures++;
			fprintf(stderr, "probeDuration(%s) took %.0f ms\n", k.name.c_str(), ms);
		}
		double took = 1;
		CHECK_EQ(probeDuration(path, &took), secs);
		CHECK_EQ(took, 0.0);	// cached, -1 too
		double cached = 0;
		CHECK_EQ(cachedDuration(path, cached) && cached == secs, true);
		unlink(path.c_str());
	}
	// the kinds with no length in their headers: not even opened (the probe would read their ends)
	CHECK_EQ(durationInHeader("a/b.TS"), false);
	CHECK_EQ(durationInHeader("x.m2ts"), false);
	CHECK_EQ(durationInHeader("x.vob"), false);
	CHECK_EQ(durationInHeader("x.aac"), false);
	CHECK_EQ(durationInHeader("x.mkv"), true);
	CHECK_EQ(durationInHeader("x.mp3"), true);
	CHECK_EQ(durationInHeader("noext"), true);
	CHECK_EQ(durationInHeader("x.AC3"), false);
	CHECK_EQ(durationInHeader("x.m2v"), false);
	CHECK_EQ(durationInHeader("x.h264"), false);
	CHECK_EQ(durationInHeader("x.mp4"), true);
	const unsigned char m1[] = {0xff, 0xfb, 0x90, 0x64}, m2[] = {0xff, 0xf3, 0x80, 0xc4}, l2[] = {0xff, 0xfd, 0x90, 0x64}, junk[] = {0x49, 0x44, 0x33, 0x04};
	CHECK_EQ(mp3FrameBitrate(m1, 4), 128000);	// MPEG-1 Layer III, 128 kb/s, 44.1 kHz
	CHECK_EQ(mp3FrameBitrate(m2, 4), 64000);	// MPEG-2 Layer III, 64 kb/s
	CHECK_EQ(mp3FrameBitrate(l2, 4), 0);		// Layer II
	CHECK_EQ(mp3FrameBitrate(junk, 4), 0);
	CHECK_EQ(mp3FrameBitrate(m1, 3), 0);
	// frames that agree (CBR) give their bitrate; one that differs (VBR), or too few, none
	std::string frames;
	for (int i = 0; i < 10; i++) frames += std::string("\xff\xfb\x90\x64", 4) + std::string(413, '\0');
	CHECK_EQ(mp3CbrBitrate((const unsigned char*)frames.data(), frames.size()), 128000);
	CHECK_EQ(mp3CbrBitrate((const unsigned char*)frames.data(), 417 * 5), 0);
	std::string vbr = frames.substr(0, 417 * 4) + std::string("\xff\xfb\xa0\x64", 4) + std::string(518, '\0') + frames;	// a 160 kb/s frame
	CHECK_EQ(mp3CbrBitrate((const unsigned char*)vbr.data(), vbr.size()), 0);
	{
		std::string ts = write("clip.ts", wav);	// (a WAV inside: opened, it would say 2 s)
		double took = 1;
		CHECK_EQ(probeDuration(ts, &took), -1.0);
		CHECK_EQ(took, 0.0);
		unlink(ts.c_str());
	}
	CHECK_EQ(probeDuration(D + "/gone.mp3"), -1.0);
	CHECK_EQ(probeDuration(D), -1.0);	// a folder
	rmdir(dir);
	av_log_set_level(level);
}

// the durations kept across runs: the file a cache writes, a torn last line, and mpv's own length recorded
static void testDurationFile()
{
	char dir[] = "/tmp/bp-durfile-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string D = dir, file = D + "/durations.txt";
	auto a = durationKey("/media/a.mp3", 10, 100), b = durationKey("/media/b.mkv", 20, 200), c = durationKey("/media/c.mp4", 30, 300);
	{
		DurationCache cache;
		CHECK_EQ(cache.load(file), true);	// (no file yet: made, empty)
		cache.put(a, 214.5);
		cache.put(b, -1);	// a known "none" is kept across runs too
		cache.put(c, 3600);
	}
	{
		DurationCache cache;
		CHECK_EQ(cache.load(file), true);
		double d = 0;
		CHECK_EQ(cache.size(), (size_t)3);
		CHECK_EQ(cache.find(a, d) && d == 214.5, true);
		CHECK_EQ(cache.find(b, d) && d == -1, true);
		CHECK_EQ(cache.find(c, d) && d == 3600, true);
		cache.put(durationKey("/media/d.avi", 40, 400), 12.25);	// after load: appended, so the next run has it
	}
	{
		DurationCache cache;
		CHECK_EQ(cache.load(file), true);
		double d = 0;
		CHECK_EQ(cache.size(), (size_t)4);
		CHECK_EQ(cache.find(durationKey("/media/d.avi", 40, 400), d) && d == 12.25, true);
		// a torn last line (the card lost power while writing it): every whole line before it still loads
		std::ofstream(file, std::ios::app | std::ios::binary) << "torn line";
	}
	{
		DurationCache cache;
		CHECK_EQ(cache.load(file), true);
		double d = 0;
		CHECK_EQ(cache.size(), (size_t)4);
		CHECK_EQ(cache.find(c, d) && d == 3600, true);
	}
	// recordDuration: a real file under its real path, size and mtime, read back the way the lists do
	{
		std::string clip = D + "/clip.mp4";
		std::ofstream(clip, std::ios::binary) << std::string(200000, 'x');
		recordDuration(clip, 95.5);
		// recordDuration keys it by its real path (on a Mac /tmp is /private/tmp), as the lists look it up
		char real[PATH_MAX] = {0};
		std::string realPath = realpath(clip.c_str(), real) ? real : "";
		double d = 0;
		CHECK_EQ(realPath.empty(), false);
		CHECK_EQ(cachedDuration(realPath, d) && d == 95.5, true);
		recordDuration(clip, 0);	// not a sane length: the known one stays
		CHECK_EQ(cachedDuration(realPath, d) && d == 95.5, true);
		unlink(clip.c_str());
	}
	unlink(file.c_str());
	unlink((file + ".tmp").c_str());
	rmdir(dir);
}

// the cards' media index (docs/redesign/components.md › "Search and Music: the index"): the folders that count,
// the fold, the walk with its tag cache, the grouping into albums and artists, and the query
static void testMediaIndex()
{
	// ---- section membership: only a file under the section's own folders belongs to it (a book opened from
	// Files elsewhere stays out of Books; the same rule for songs and videos)
	{
		std::vector<std::string> f = {"/mnt/sd/Books", "/mnt/sd2/Ebooks/"};
		CHECK_EQ(pathUnderFolders("/mnt/sd/Books/a.epub", f), true);
		CHECK_EQ(pathUnderFolders("/mnt/sd2/Ebooks/x/y.pdf", f), true);
		CHECK_EQ(pathUnderFolders("/mnt/sd/Downloads/a.epub", f), false);
		CHECK_EQ(pathUnderFolders("/mnt/sd/Books2/a.epub", f), false);
		CHECK_EQ(pathUnderFolders("/mnt/sd/Books", f), false);
		CHECK_EQ(pathUnderFolders("/mnt/sd/Books/a.epub", {}), false);
	}
	// ---- the folders' names, any capitals
	for (const char* n : {"Music", "music", "MUSIC", "Musics", "mUsIcS"})
		CHECK_EQ(isMusicFolderName(n), true);
	for (const char* n : {"", "My Music", "mus", "musick", "Music ", "Musi"})
		CHECK_EQ(isMusicFolderName(n), false);
	for (const char* n : {"Videos", "VIDEOS", "Movies", "movies"})
		CHECK_EQ(isVideosFolderName(n), true);
	for (const char* n : {"Video", "Movie", "My Videos", "video"})
		CHECK_EQ(isVideosFolderName(n), false);

	// ---- the fold: case and accents off, for matching only
	CHECK_EQ(foldText("Café"), "cafe");
	CHECK_EQ(foldText("ÜBER ALLES"), "uber alles");
	CHECK_EQ(foldText("Æon FlØde"), "aeon flode");
	CHECK_EQ(foldText("ÀÉÎÕÜ ÿ"), "aeiou y");
	CHECK_EQ(foldText("Straße"), "strasse");
	CHECK_EQ(foldText("Žůžek"), "zuzek");
	CHECK_EQ(foldText("\xd0\x9c\xd0\xa3\xd0\x97\xd0\xab\xd0\x9a\xd0\x90"), "\xd0\xbc\xd1\x83\xd0\xb7\xd1\x8b\xd0\xba\xd0\xb0");	// МУЗЫКА -> музыку (Cyrillic keeps its own case)
	CHECK_EQ(foldText("\xce\xa3\xce\xa9\xce\xa3"), "\xcf\x83\xcf\x89\xcf\x83");	// ΣΩΣ -> σως (Greek too)
	CHECK_EQ(foldText("cafe\xcc\x81"), "cafe");	// (a combining mark only decorates the letter before it)
	CHECK_EQ(foldText("plain 123"), "plain 123");

	// ---- a card: several Music folders on it, a Videos and a Movies, and a file named like a folder
	char card[] = "/tmp/bp-media-XXXXXX";
	if (!mkdtemp(card)) { failures++; return; }
	std::string C = card;
	auto mkdirAt = [&](const std::string& p) { CHECK_EQ(mkdir(p.c_str(), 0755), 0); };
	auto write = [&](const std::string& p, const std::string& bytes) {
		std::ofstream(p, std::ios::binary) << bytes;
		return p;
	};
	std::function<void(const std::string&)> rmrf = [&](const std::string& dir) {
		if (DIR* d = opendir(dir.c_str()))
		{
			while (dirent* e = readdir(d))
			{
				if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
				std::string p = dir + "/" + e->d_name;
				struct stat st;
				if (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) rmrf(p);
				else unlink(p.c_str());
			}
			closedir(d);
		}
		rmdir(dir.c_str());
	};
	mkdirAt(C + "/Music");
	mkdirAt(C + "/Musics");		// (a card may have several, all read as one)
	mkdirAt(C + "/Videos");
	mkdirAt(C + "/MOVIES");
	write(C + "/MUSIC", "a file named like a folder, not one\n");	// (never listed)
	{
		const char* hadIndex = getenv("BP_INDEX"), *hadBrowse = getenv("BP_BROWSE");
		setenv("BP_INDEX", C.c_str(), 1);
		MediaFolders f = mediaFolders();
		CHECK_EQ(f.music.size(), (size_t)2);
		CHECK_EQ(f.music[0], C + "/Music");
		CHECK_EQ(f.music[1], C + "/Musics");
		CHECK_EQ(f.videos.size(), (size_t)2);
		CHECK_EQ(f.videos[0], C + "/Videos");
		CHECK_EQ(f.videos[1], C + "/MOVIES");
		// without BP_INDEX the browser's own test roots stand in
		setenv("BP_INDEX", "", 1);
		setenv("BP_BROWSE", C.c_str(), 1);
		f = mediaFolders();
		CHECK_EQ(f.music.size(), (size_t)2);
		CHECK_EQ(f.videos.size(), (size_t)2);
		if (hadIndex) setenv("BP_INDEX", hadIndex, 1); else unsetenv("BP_INDEX");
		if (hadBrowse) setenv("BP_BROWSE", hadBrowse, 1); else unsetenv("BP_BROWSE");
	}

	// ---- the Books shelves' folders, their walk, and the line's words
	for (const char* n : {"Books", "BOOKS", "Ebook", "EBOOKS", "ebooks"})
		CHECK_EQ(isBookFolderName(n), true);
	for (const char* n : {"Book", "Docs", "Documents", "My Books", "books "})
		CHECK_EQ(isBookFolderName(n), false);
	{
		const char* hadIndex = getenv("BP_INDEX"), *hadBrowse = getenv("BP_BROWSE");
		setenv("BP_INDEX", C.c_str(), 1);
		mkdirAt(C + "/Books");
		mkdirAt(C + "/Ebooks");
		mkdirAt(C + "/Documents");	// (not a Books folder: Files opens what is there)
		write(C + "/BOOKS", "a file named like a folder, not one\n");	// (never listed)
		std::vector<std::string> bf = bookFolders();
		CHECK_EQ(bf.size(), (size_t)2);
		CHECK_EQ(bf[0], C + "/Books");
		CHECK_EQ(bf[1], C + "/Ebooks");
		// the walk: every book file under them, however deep; hidden and dotted folders out; by name, natural
		auto rowNameOf = [](const std::vector<MediaBook>& books, size_t i) {
			std::string n = books[i].path.substr(books[i].path.rfind('/') + 1);
			size_t dot = n.rfind('.');
			if (dot != std::string::npos && dot > 0) n.resize(dot);
			return n;
		};
		mkdirAt(C + "/Books/Deep");
		write(C + "/Books/Novel.epub", "a");
		write(C + "/Books/notes.txt", "n");
		write(C + "/Books/Deep/Paper 2.pdf", "p");
		write(C + "/Books/Deep/Paper 10.pdf", "p");	// (natural: 2 before 10)
		write(C + "/Books/Comic.cbz", "c");
		write(C + "/Books/cover.jpg", "no");			// (a book file only)
		write(C + "/Ebooks/Manual.pdf", "m");
		write(C + "/Documents/Brochure.pdf", "b");	// (never listed)
		std::vector<MediaBook> books = listBooks(bf);
		// (a build without pdfium, e.g. the plain Linux check, doesn't read PDFs: the three PDFs aren't books there)
		if (!isDocumentName("x.pdf"))
		{
			CHECK_EQ(books.size(), (size_t)2);	// (notes.txt: not a book)
			CHECK_EQ(rowNameOf(books, 0), "Comic");
			CHECK_EQ(rowNameOf(books, 1), "Novel");
		}
		else
		{
		CHECK_EQ(books.size(), (size_t)5);	// (notes.txt: not a book)
		CHECK_EQ(rowNameOf(books, 0), "Comic");
		CHECK_EQ(rowNameOf(books, 1), "Manual");
		CHECK_EQ(rowNameOf(books, 2), "Novel");
		CHECK_EQ(rowNameOf(books, 3), "Paper 2");
		CHECK_EQ(rowNameOf(books, 4), "Paper 10");
		}
		// the line's words: the folders' kinds as one phrase, and which cards hold them
		CHECK_EQ(mediaFromWords({C + "/Music", C + "/Musics"}), "Music on this card");
		CHECK_EQ(mediaFromWords({C + "/Videos", C + "/MOVIES"}), "Videos and Movies on this card");
		CHECK_EQ(mediaFromWords({C + "/Books", C + "/Ebooks"}), "Books and Ebooks on this card");
		CHECK_EQ(mediaFromWords({}), "");
		CHECK_EQ(mediaCards().size(), (size_t)1);
		// two cards: both words
		char card2[] = "/tmp/bp-media2-XXXXXX";
		if (mkdtemp(card2))
		{
			std::string C2 = card2;
			mkdirAt(C2 + "/Music");
			std::string both = std::string(C) + ":" + C2;
			setenv("BP_INDEX", both.c_str(), 1);
			MediaFolders f = mediaFolders();
			CHECK_EQ(f.music.size(), (size_t)3);
			CHECK_EQ(mediaFromWords(f.music), "3 folders on both cards");
			CHECK_EQ(mediaCards().size(), (size_t)2);
			rmrf(C2);
		}
		if (hadIndex) setenv("BP_INDEX", hadIndex, 1); else unsetenv("BP_INDEX");
		if (hadBrowse) setenv("BP_BROWSE", hadBrowse, 1); else unsetenv("BP_BROWSE");
	}

	// ---- the libraries' sources: the count rule, the empty words, the first start's folders
	{
		const char* hadIndex = getenv("BP_INDEX"), *hadBrowse = getenv("BP_BROWSE");
		char cardA[] = "/tmp/bp-src-a-XXXXXX", cardB[] = "/tmp/bp-src-b-XXXXXX", stateD[] = "/tmp/bp-src-s-XXXXXX";
		if (mkdtemp(cardA) && mkdtemp(cardB) && mkdtemp(stateD))
		{
			std::string A = cardA, B = cardB, S = stateD;
			auto isDirectory = [](const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); };
			std::string both = A + ":" + B;
			setenv("BP_INDEX", both.c_str(), 1);
			CHECK_EQ(mediaFromWords({A + "/Videos", A + "/Movies", B + "/Videos"}), "3 folders on both cards");
			CHECK_EQ(mediaFromWords({A + "/Videos", A + "/Movies", A + "/roms/videos"}), "3 folders on this card");
			CHECK_EQ(mediaEmptyWords({A + "/Videos"}), "Videos is empty on this card");
			CHECK_EQ(mediaEmptyWords({A + "/Videos", B + "/Movies"}), "Videos and Movies are empty on both cards");
			CHECK_EQ(mediaEmptyWords({}), "");
			CHECK_EQ(cardWord(B + "/Music"), "Second card");
			CHECK_EQ(sourceLabel(A + "/roms/videos"), "This card / roms / videos");
			// first start: only the main card, only the sections with no folder of any of their names
			mkdirAt(A + "/movies");
			mkdirAt(B + "/Books");
			CHECK_EQ(makeLibraryFolders(S), 2);			// Music and Books on A; Videos is "movies"
			CHECK_EQ(isDirectory(A + "/Music"), true);
			CHECK_EQ(isDirectory(A + "/Books"), true);
			CHECK_EQ(isDirectory(A + "/Videos"), false);
			CHECK_EQ(isDirectory(B + "/Music"), false);	// never on a second card
			rmrf(A + "/Music");
			CHECK_EQ(makeLibraryFolders(S), 0);			// once: a deleted folder stays deleted
			CHECK_EQ(isDirectory(A + "/Music"), false);
			rmrf(A);
			rmrf(B);
			rmrf(S);
		}
		if (hadIndex) setenv("BP_INDEX", hadIndex, 1); else unsetenv("BP_INDEX");
		if (hadBrowse) setenv("BP_BROWSE", hadBrowse, 1); else unsetenv("BP_BROWSE");
	}

	// ---- the walk: songs and music videos under Music, videos under Videos, tags from a fake reader
	MediaFolders folders;
	folders.music = {C + "/Music", C + "/Musics"};
	folders.videos = {C + "/Videos", C + "/MOVIES"};
	mkdirAt(C + "/Music/Album One");
	mkdirAt(C + "/Music/.dotted");
	mkdirAt(C + "/Music/Hidden");
	write(C + "/Music/Hidden/.hidden", "");		// (hidden folders, while they are hidden, are not in it)
	write(C + "/Music/Hidden/x.mp3", "x");
	write(C + "/Music/.dotted/y.mp3", "y");
	write(C + "/Music/notes.txt", "no");
	write(C + "/Music/cover.jpg", "no");
	write(C + "/Music/Album One/01 First.mp3", "one");
	write(C + "/Music/Album One/02 Second.mp3", "two");
	write(C + "/Music/Show.mkv", "v");
	mkdirAt(C + "/Videos/Deep");
	write(C + "/Videos/A Movie.mp4", "a");
	write(C + "/Videos/Deep/B Movie.mp4", "b");
	std::map<std::string, MediaTags> tagWords;
	MediaTags first;
	first.title = "First Song";
	first.artist = "Artist A";
	first.albumArtist = "Artist A";
	first.album = "Album One";
	first.track = 1;
	first.year = 2020;
	first.duration = 61;
	tagWords[C + "/Music/Album One/01 First.mp3"] = first;
	int read = 0;
	TagReader fake = [&](const std::string& path, long long, int64_t, MediaTags& out) {
		read++;
		auto it = tagWords.find(path);
		if (it != tagWords.end()) out = it->second;
		return true;
	};
	WalkGate go = [] { return true; };
	auto titlesOf = [](MediaWalk& w) {
		std::vector<std::string> titles;	// (the walk's own order is the card's listing order: never relied on)
		for (auto& s : w.songs) titles.push_back(w.words.at(s.title));
		std::sort(titles.begin(), titles.end());
		return titles;
	};
	const std::string cacheFile = C + "/media-index.tsv";
	// the walk's order is the card's listing order: find a song by what it is
	auto byTitle = [&](MediaWalk& w, const char* title) -> const MediaSong& {
		for (auto& s : w.songs)
			if (w.words.at(s.title) == title) return s;
		failures++;
		fprintf(stderr, "no song titled %s\n", title);
		return w.songs[0];
	};
	{
		MediaTagCache cache;
		CHECK_EQ(cache.load(cacheFile), true);
		MediaWalk w;
		CHECK_EQ(walkMedia(folders, fake, cache, go, w), true);
		CHECK_EQ(w.songs.size(), (size_t)3);		// two songs and the music video
		CHECK_EQ(w.videos.size(), (size_t)2);
		CHECK_EQ(w.probed, 3);
		CHECK_EQ(w.kept, 0);
		CHECK_EQ(read, 3);
		CHECK_EQ(w.failed.empty(), true);
		CHECK_EQ(titlesOf(w), std::vector<std::string>({"02 Second", "First Song", "Show"}));
		const MediaSong& sFirst = byTitle(w, "First Song");
		CHECK_EQ(sFirst.track, 1);
		CHECK_EQ(sFirst.year, 2020);
		CHECK_EQ(sFirst.duration, 61);
		CHECK_EQ(w.words.at(sFirst.album), "Album One");
		// an untagged song goes by its own name, in its folder's album
		const MediaSong& sSecond = byTitle(w, "02 Second");
		CHECK_EQ(w.words.at(sSecond.album), "Album One");
		// the video in a Music folder: marked, in its folder's album (its tags would sit it in its own)
		const MediaSong& sShow = byTitle(w, "Show");
		CHECK_EQ(sShow.video, true);
		CHECK_EQ(w.words.at(sShow.album), "Music");
		for (auto& v : w.videos)
			if (v.path == C + "/Videos/A Movie.mp4") CHECK_EQ(v.size, (long long)1);
	}
	{
		// the same card again, through the cache file: nothing is opened a second time
		int readBefore = read;
		MediaTagCache cache;
		CHECK_EQ(cache.load(cacheFile), true);
		MediaWalk w;
		// the live counters, as the reading notice reads them: every folder done of every one seen, the files
		// read, and no card being walked once the walk is over
		WalkCounters live;
		CHECK_EQ(walkMedia(folders, fake, cache, go, w, &live), true);
		CHECK_EQ(live.foldersDone.load(), live.foldersKnown.load());
		CHECK_EQ(live.foldersDone.load() >= 3, true);		// (Music's Album One, Videos, the roms stand-in as built)
		CHECK_EQ(live.songs.load(), 3);
		CHECK_EQ(live.videos.load(), 2);
		CHECK_EQ(live.card.load(), -1);
		CHECK_EQ(w.kept, 3);
		CHECK_EQ(w.probed, 0);
		CHECK_EQ(read, readBefore);
		CHECK_EQ(titlesOf(w), std::vector<std::string>({"02 Second", "First Song", "Show"}));
		CHECK_EQ(byTitle(w, "First Song").track, 1);	// (the words came back as they were)
		CHECK_EQ(byTitle(w, "Show").video, true);
	}
	{
		// one file changed: only it is read again
		write(C + "/Music/Album One/01 First.mp3", "one and more");
		int readBefore = read;
		MediaTagCache cache;
		CHECK_EQ(cache.load(cacheFile), true);
		MediaWalk w;
		CHECK_EQ(walkMedia(folders, fake, cache, go, w), true);
		CHECK_EQ(w.kept, 2);
		CHECK_EQ(w.probed, 1);
		CHECK_EQ(read, readBefore + 1);
	}
	{
		// the gate says no (a quit): not a whole answer, and nothing is kept from it
		MediaTagCache cache;
		MediaWalk w;
		CHECK_EQ(walkMedia(folders, fake, cache, [] { return false; }, w), false);
		CHECK_EQ(w.songs.size(), (size_t)0);
	}

	{
		// a root that starts with a dot (the player's test roots are relative, ".scratch/cards"): its files count
		// all the same — the walk knows a file by its own name, never by its whole path
		char was[PATH_MAX] = {0};
		if (!getcwd(was, sizeof was)) { failures++; return; }
		if (chdir(C.c_str()) != 0) { failures++; return; }
		MediaFolders dot;
		dot.music = {"./Music"};
		dot.videos = {"./Videos"};
		MediaTagCache cache;
		MediaWalk w;
		CHECK_EQ(walkMedia(dot, fake, cache, go, w), true);
		CHECK_EQ(w.songs.size(), (size_t)3);
		CHECK_EQ(w.videos.size(), (size_t)2);
		CHECK_EQ(chdir(was), 0);
	}

	// ---- the cache file on its own: round trip, a rewritten file a miss, a torn line tolerated
	{
		const std::string f2 = C + "/cache.tsv";
		{
			MediaTagCache a;
			CHECK_EQ(a.load(f2), true);
			MediaTags t;
			t.title = "T";
			t.artist = "A";
			t.albumArtist = "AA";
			t.album = "AL";
			t.track = 3;
			t.disc = 2;
			t.year = 2021;
			t.duration = 95.7;
			a.put("/m/one.mp3", 10, 100, t, false);
			MediaTags v;
			v.title = "V";
			a.put("/m/two.mkv", 20, 200, v, true);
		}
		{
			MediaTagCache b;
			CHECK_EQ(b.load(f2), true);
			CHECK_EQ(b.size(), (size_t)2);
			MediaTags t;
			CHECK_EQ(b.find("/m/one.mp3", 10, 100, t), true);
			CHECK_EQ(t.title, "T");
			CHECK_EQ(t.artist, "A");
			CHECK_EQ(t.albumArtist, "AA");
			CHECK_EQ(t.album, "AL");
			CHECK_EQ(t.track, 3);
			CHECK_EQ(t.disc, 2);
			CHECK_EQ(t.year, 2021);
			CHECK_EQ(t.duration, 96.0);		// (a whole second is plenty for a row)
			CHECK_EQ(b.find("/m/one.mp3", 11, 100, t), false);		// rewritten: another file
			CHECK_EQ(b.find("/m/one.mp3", 10, 101, t), false);
			CHECK_EQ(b.find("/m/two.mkv", 20, 200, t), true);
			CHECK_EQ(t.title, "V");
			// a word with a tab or a newline in it reads back with the spaces it folds to
			MediaTags tab;
			tab.title = "a\tb\nc";
			b.put("/m/tab.mp3", 1, 1, tab, false);
			// a path that can't sit on one line is simply not kept
			b.put("/m/ta\tb.mp3", 1, 1, tab, false);
		}
		{
			MediaTagCache c;
			CHECK_EQ(c.load(f2), true);
			CHECK_EQ(c.size(), (size_t)3);
			MediaTags t;
			CHECK_EQ(c.find("/m/tab.mp3", 1, 1, t), true);
			CHECK_EQ(t.title, "a b c");
			// a torn last line (power lost on the card while it was written): whole lines before it still load
			std::ofstream(f2, std::ios::app | std::ios::binary) << "torn";
		}
		{
			MediaTagCache d;
			CHECK_EQ(d.load(f2), true);
			CHECK_EQ(d.size(), (size_t)3);
			MediaTags t;
			CHECK_EQ(d.find("/m/one.mp3", 10, 100, t), true);
		}
	}

	// ---- grouping: albums by album artist + album, artists by name with the unknown last
	{
		MediaWords w;
		auto song = [&](const char* title, const char* artist, const char* albumArtist, const char* album,
			int track, const std::string& path) {
			MediaTags t;
			t.title = title;
			t.artist = artist;
			t.albumArtist = albumArtist;
			t.album = album;
			t.track = track;
			MediaSong s;
			internSong(w, s, path, t);
			return s;
		};
		std::vector<MediaSong> songs;
		songs.push_back(song("T2", "BB", "BB", "X", 2, "/card/Music/X/2.mp3"));
		songs.push_back(song("T1", "BB", "BB", "X", 1, "/card/Music/X/1.mp3"));
		songs.push_back(song("T3", "AA", "", "Y", 0, "/card/Music/Y/3.mp3"));
		// an untagged song: its own name, its folder's album, an unknown artist
		songs.push_back(song("", "", "", "", 0, "/card/Music/Loose/z.mp3"));
		// a music video with tags: one of its album's songs, marked
		MediaSong vid = song("Live", "BB", "BB", "X", 0, "/card/Music/X/live.mkv");
		vid.video = true;
		songs.push_back(vid);
		std::shared_ptr<const MediaSnapshot> snap = groupMediaSnapshot(std::move(w), std::move(songs), {},
			{"/card/Music"}, {"/card/Videos"});
		CHECK_EQ(snap->artists.size(), (size_t)3);
		CHECK_EQ(snap->at(snap->artists[0].name), "AA");
		CHECK_EQ(snap->at(snap->artists[1].name), "BB");
		CHECK_EQ(snap->artists[2].name, (uint32_t)0);		// the unknown artist, last
		CHECK_EQ(snap->artists[1].songs, (uint32_t)3);		// BB: two songs and the video
		CHECK_EQ(snap->artists[1].albums.size(), (size_t)1);
		const MediaAlbum& x = snap->albums[snap->artists[1].albums[0]];
		CHECK_EQ(snap->at(x.name), "X");
		CHECK_EQ(x.songs.size(), (size_t)3);
		// in track order, an untracked one (the video) by its name
		CHECK_EQ(snap->at(snap->songs[x.songs[0]].title), "T1");
		CHECK_EQ(snap->at(snap->songs[x.songs[1]].title), "T2");
		CHECK_EQ(snap->songs[x.songs[2]].video, true);
		CHECK_EQ(snap->at(snap->albums[snap->artists[0].albums[0]].name), "Y");
		CHECK_EQ(snap->at(snap->albums[snap->artists[2].albums[0]].name), "Loose");
		CHECK_EQ(snap->musicFolders, std::vector<std::string>({"/card/Music"}));
		// the read API: a generation for a page's signature, and the snapshot the worker last committed
		MediaIndex idx;
		CHECK_EQ(idx.generation(), 0u);
		idx.commit(snap);
		CHECK_EQ(idx.generation(), 1u);
		CHECK_EQ(idx.snapshot().get(), snap.get());
		CHECK_EQ(idx.snapshot()->artists.size(), (size_t)3);
	}

	// ---- the query
	{
		MediaWords w;
		auto song = [&](const char* title, const char* artist, const char* album) {
			MediaTags t;
			t.title = title;
			t.artist = artist;
			t.album = album;
			MediaSong s;
			internSong(w, s, std::string("/m/") + title + ".mp3", t);
			return s;
		};
		std::vector<MediaSong> songs;
		songs.push_back(song("Café", "Béla", "Música"));
		songs.push_back(song("Not Café", "Béla", "Música"));
		songs.push_back(song("Other", "Someone", "Else"));
		songs.back().path = "/m/Ultramangaia_ED2_Beat_on_Dream_on.mp3";	// untagged by name: found by its file name
		std::vector<MediaVideo> videos;
		MediaVideo a, b;
		a.path = "/v/A Movie.mp4";
		b.path = "/v/B Movie.mp4";
		videos.push_back(a);
		videos.push_back(b);
		std::shared_ptr<const MediaSnapshot> snap = groupMediaSnapshot(std::move(w), std::move(songs),
			std::move(videos), {}, {});
		// a hit that starts with the query before one that only holds it
		SearchHits h = mediaSearch(*snap, {"Book One.epub"}, "cafe");
		CHECK_EQ(h.songs, std::vector<uint32_t>({0, 1}));
		h = mediaSearch(*snap, {"Book One.epub"}, "MÚSICA");
		CHECK_EQ(h.songs, std::vector<uint32_t>({0, 1}));	// accents and case never matter; the album counts
		h = mediaSearch(*snap, {}, "bela zzz");
		CHECK_EQ(h.songs.empty(), true);		// every word must sit somewhere
		h = mediaSearch(*snap, {}, "bela");
		CHECK_EQ(h.songs, std::vector<uint32_t>({0, 1}));
		h = mediaSearch(*snap, {}, "gaia");
		CHECK_EQ(h.songs, std::vector<uint32_t>({2}));
		h = mediaSearch(*snap, {}, "beat dream someone");	// the name's _ read as spaces, tags count too
		CHECK_EQ(h.songs, std::vector<uint32_t>({2}));
		h = mediaSearch(*snap, {}, "movie");
		CHECK_EQ(h.videos.size(), (size_t)2);
		h = mediaSearch(*snap, {}, "a movie");
		CHECK_EQ(h.videos, std::vector<uint32_t>({0}));		// "b movie" holds no "a"
		h = mediaSearch(*snap, {"Book One.epub"}, "book");
		CHECK_EQ(h.files, std::vector<uint32_t>({0}));
		h = mediaSearch(*snap, {"Book One.epub"}, "   ");
		CHECK_EQ(h.songs.empty() && h.videos.empty() && h.files.empty(), true);
	}

	// ---- the query's containers: artists, albums, the folders inside the Music and the Videos folders
	{
		MediaWords w;
		std::vector<MediaSong> songs;
		auto song = [&](const char* path, const char* title, const char* artist, const char* album) {
			MediaTags t;
			t.title = title;
			t.artist = artist;
			t.album = album;
			MediaSong s;
			internSong(w, s, path, t);
			s.path = path;
			songs.push_back(s);
		};
		song("/card/Music/Rock/Abbey Road/Come Together.mp3", "Come Together", "The Beatles", "Abbey Road");
		song("/card/Music/Rock/Abbey Road/Something.mp3", "Something", "The Beatles", "Abbey Road");
		song("/card/Music/Rock/Beatles Live/Help.mp3", "Help", "The Beatles", "Beatles Live");
		song("/card/Music/Jazz/Road Songs/Blue.mp3", "Blue", "Roadhouse Trio", "Blue Roads");
		std::vector<MediaVideo> videos;
		for (const char* p : {"/card/Videos/Shows/Road Trip/e1.mp4", "/card/Videos/Shows/Road Trip/e2.mp4",
			"/card/Videos/Roadrunner/a.mp4", "/card/Videos/x.mp4"})
		{
			MediaVideo v;
			v.path = p;
			videos.push_back(v);
		}
		std::shared_ptr<const MediaSnapshot> snap = groupMediaSnapshot(std::move(w), std::move(songs),
			std::move(videos), {"/card/Music"}, {"/card/Videos"});
		auto albumNames = [&](const SearchHits& h) {
			std::vector<std::string> out;
			for (uint32_t i : h.albums) out.push_back(snap->at(snap->albums[i].name));
			return out;
		};
		auto folderList = [](const std::vector<SearchFolder>& f) {
			std::string out;
			for (auto& x : f) out += x.path + "=" + std::to_string(x.count) + ";";
			return out;
		};
		SearchHits h = mediaSearch(*snap, {}, "road");
		CHECK_EQ(h.artists.size(), (size_t)1);
		CHECK_EQ(snap->at(snap->artists[h.artists[0]].name), "Roadhouse Trio");
		// (neither album's name starts with it: the albums' own order, by artist)
		CHECK_EQ(albumNames(h), std::vector<std::string>({"Blue Roads", "Abbey Road"}));
		// a folder by its own name, at any depth, with what is under it; one that starts with the query first
		CHECK_EQ(folderList(h.musicFolders), "/card/Music/Jazz/Road Songs=1;/card/Music/Rock/Abbey Road=2;");
		CHECK_EQ(folderList(h.videoFolders), "/card/Videos/Shows/Road Trip=2;/card/Videos/Roadrunner=1;");
		// a song by its title before the ones found only by their album's or artist's words
		{
			std::vector<std::string> titles;
			for (uint32_t i : h.songs) titles.push_back(snap->at(snap->songs[i].title));
			CHECK_EQ(titles, std::vector<std::string>({"Blue", "Come Together", "Something"}));
			SearchHits t = mediaSearch(*snap, {}, "some");
			CHECK_EQ(t.songs.size(), (size_t)1);
		}
		// an album by its name first, then the ones found by their artist's
		h = mediaSearch(*snap, {}, "BEATLES");
		CHECK_EQ(h.artists.size(), (size_t)1);
		CHECK_EQ(albumNames(h), std::vector<std::string>({"Beatles Live", "Abbey Road"}));
		CHECK_EQ(folderList(h.musicFolders), "/card/Music/Rock/Beatles Live=1;");
		h = mediaSearch(*snap, {}, "beatles abbey");	// the words across the album's name and its artist's
		CHECK_EQ(albumNames(h), std::vector<std::string>({"Abbey Road"}));
		CHECK_EQ(h.artists.empty(), true);
		// a folder with folders in it counts everything below; the Music and Videos folders themselves are no result
		h = mediaSearch(*snap, {}, "rock");
		CHECK_EQ(folderList(h.musicFolders), "/card/Music/Rock=3;");
		h = mediaSearch(*snap, {}, "shows");
		CHECK_EQ(folderList(h.videoFolders), "/card/Videos/Shows=2;");
		h = mediaSearch(*snap, {}, "music");
		CHECK_EQ(h.musicFolders.empty(), true);
		h = mediaSearch(*snap, {}, "videos");
		CHECK_EQ(h.videoFolders.empty(), true);
		h = mediaSearch(*snap, {}, "");
		CHECK_EQ(h.albums.empty() && h.artists.empty() && h.musicFolders.empty() && h.videoFolders.empty(), true);
	}

	// (the card's tree, gone)
	rmrf(C);
}

static void testMangaNames()
{
	// pages: the picture kinds whatever their case, and nothing else
	for (const char* n : {"1.jpg", "2.JPEG", "3.png", "4.WebP", "5.gif", "6.avif", "7.BMP", "ch1/10.jpg"})
		CHECK_EQ(isPageImage(n), true);
	for (const char* n : {"", "1.txt", "page", "page.jpg.txt", "ch1/", ".1.jpg", "ch1/.1.jpg", "ch1/__MACOSX/1.jpg",
			    "__MACOSX/1.jpg"})
		CHECK_EQ(isPageImage(n), false);

	// a chapter's pages in the browser's natural order (naturalLess, tested with the browser): 2 before 10
	std::vector<std::string> pages = {"page10.jpg", "page2.jpg", "Page1.jpg", "ch1/10.jpg", "ch1/2.jpg"};
	sortPages(pages);
	CHECK_EQ(pages[0], std::string("ch1/2.jpg"));
	CHECK_EQ(pages[1], std::string("ch1/10.jpg"));
	CHECK_EQ(pages[2], std::string("Page1.jpg"));
	CHECK_EQ(pages[3], std::string("page2.jpg"));
	CHECK_EQ(pages[4], std::string("page10.jpg"));

	// the chapter markers, mixed case and all
	CHECK_EQ(chapterNumber("Chapter 12"), 12.0);
	CHECK_EQ(chapterNumber("CHAPTER 12"), 12.0);
	CHECK_EQ(chapterNumber("Ch.12"), 12.0);
	CHECK_EQ(chapterNumber("ch 12.5"), 12.5);
	CHECK_EQ(chapterNumber("c012"), 12.0);
	CHECK_EQ(chapterNumber("#12"), 12.0);
	CHECK_EQ(chapterNumber("Ep 3"), 3.0);
	CHECK_EQ(chapterNumber("EP 3"), 3.0);
	CHECK_EQ(chapterNumber("Chapter 007"), 7.0);
	CHECK_EQ(chapterNumber("Vol.2 Ch.10.5 - The Title"), 10.5);
	// no marker: the last number, but a volume's is not a chapter's
	CHECK_EQ(chapterNumber("Series Name 045.cbz"), 45.0);
	CHECK_EQ(chapterNumber("Series 2 Name 045"), 45.0);
	CHECK_EQ(chapterNumber("Series 10.5"), 10.5);
	CHECK_EQ(chapterNumber("Vol 3"), -1.0);
	CHECK_EQ(chapterNumber("Volume 02"), -1.0);
	CHECK_EQ(chapterNumber("Vol.2"), -1.0);
	CHECK_EQ(chapterNumber("Series v1.2"), -1.0);
	CHECK_EQ(chapterNumber("Series - 012 (v2)"), 12.0);	// past the volume to the chapter
	// none at all
	CHECK_EQ(chapterNumber(""), -1.0);
	CHECK_EQ(chapterNumber("no digits here"), -1.0);
	CHECK_EQ(chapterNumber("Chapter"), -1.0);

	// volumes: the word or a directly attached v
	CHECK_EQ(volumeNumber("Vol.2"), 2.0);
	CHECK_EQ(volumeNumber("Vol 2"), 2.0);
	CHECK_EQ(volumeNumber("Volume 02"), 2.0);
	CHECK_EQ(volumeNumber("v2"), 2.0);
	CHECK_EQ(volumeNumber("Series v2"), 2.0);
	CHECK_EQ(volumeNumber("VOL 07"), 7.0);
	CHECK_EQ(volumeNumber("Vol.2 Ch.10.5 - The Title"), 2.0);
	CHECK_EQ(volumeNumber(""), -1.0);
	CHECK_EQ(volumeNumber("Chapter 12"), -1.0);
	CHECK_EQ(volumeNumber("Volume"), -1.0);
	CHECK_EQ(volumeNumber("Volt 3"), -1.0);
	CHECK_EQ(volumeNumber("nav2"), -1.0);	// "v" must start a word
}

// The URL chapter's fetches: what goes out now, what is dropped when the reader moves.
static void testReaderFetchPlan()
{
	ReaderFetchPlan::State s;
	s.wanted = {4, 4, 5, 6, 7, 3};	// the Strip's list can repeat the page in view
	s.max = 3;
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{4, 5, 6}));
	s.done = {5};	// already in the page cache: no fetch
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{4, 6, 7}));
	s.inFlight = {4};	// one out: two more fit under three
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{6, 7}));
	s.failed = {6};	// a dead URL is not asked for again while wanted
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{7, 3}));
	s.inFlight = {0, 1, 2};	// the room is the cap's, not the wanted list's
	CHECK_EQ(ReaderFetchPlan::next(s), std::vector<int>{});
	s = {};
	s.wanted = {-1, 1, 1, 2};	// a bad index is dropped, a repeat is one request
	s.max = 5;
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{1, 2}));

	// the reader moved: what is in flight for a page no longer wanted at all goes
	s.wanted = {2, 3};
	s.inFlight = {1, 2, 5};
	CHECK_EQ(ReaderFetchPlan::stale(s), (std::vector<int>{1, 5}));
	s.inFlight = {2, 3};
	CHECK_EQ(ReaderFetchPlan::stale(s), std::vector<int>{});

	// a jump's target goes alone: a neighbour already out is dropped while the target is not in
	s = {};
	s.wanted = {4, 5, 6};
	s.inFlight = {3, 4, 5, 7};
	s.target = 5;
	s.targetAt = 1000;
	s.now = 1100;
	CHECK_EQ(ReaderFetchPlan::stale(s), (std::vector<int>{3, 4, 7}));
	s.targetIn = true;
	CHECK_EQ(ReaderFetchPlan::stale(s), (std::vector<int>{3, 7}));
}

// The Seek rule: a tap goes at once, a drag's seeks coalesce, and the run's last page goes once they rest.
static void testSeekRun()
{
	SeekRun r;
	// the first Seek of a run: a tap on the slider, the grid's A
	CHECK_EQ(r.seek(30, 1000) == SeekRun::Now::Commit, true);
	CHECK_EQ(r.seeks(), 1);
	CHECK_EQ(r.pending(), false);
	CHECK_EQ(r.due(1000), false);
	// more within the settle window: a drag, its target the last page passed over
	CHECK_EQ(r.seek(4, 1040) == SeekRun::Now::Hold, true);
	CHECK_EQ(r.seek(9, 1080) == SeekRun::Now::Hold, true);
	CHECK_EQ(r.pending(), true);
	CHECK_EQ(r.target(), 9);
	CHECK_EQ(r.seeks(), 3);
	// 150 ms after the last one, not before
	CHECK_EQ(r.due(1229), false);
	CHECK_EQ(r.due(1230), true);
	r.commit();
	CHECK_EQ(r.pending(), false);
	CHECK_EQ(r.target(), -1);
	CHECK_EQ(r.due(2000), false);
	// a seek after the rest is a new run, at once
	CHECK_EQ(r.seek(12, 2000) == SeekRun::Now::Commit, true);
	CHECK_EQ(r.due(2001), false);
	// a run whose target is never committed: the next seek past the window is the newest target, at once
	CHECK_EQ(r.seek(14, 2100) == SeekRun::Now::Hold, true);
	CHECK_EQ(r.seek(20, 2300) == SeekRun::Now::Commit, true);
	CHECK_EQ(r.seeks(), 1);
	// reset (a chapter closed): no run, so the next seek is a tap
	r.reset();
	CHECK_EQ(r.pending(), false);
	CHECK_EQ(r.seek(2, 1) == SeekRun::Now::Commit, true);
}

// After a jump the target goes first, alone, until it is in (or 2 s), then the preload around it.
static void testReaderFetchTargetFirst()
{
	std::vector<int> w = {4, 5, 6};
	CHECK_EQ(ReaderFetchPlan::ordered(w, 5, false, 1000, 1100), std::vector<int>{5});
	CHECK_EQ(ReaderFetchPlan::ordered(w, 5, false, 1000, 2999), std::vector<int>{5});
	CHECK_EQ(ReaderFetchPlan::ordered(w, 5, false, 1000, 3000), w);
	CHECK_EQ(ReaderFetchPlan::ordered(w, 5, true, 1000, 1100), w);	// in: the preload may go
	CHECK_EQ(ReaderFetchPlan::ordered(w, -1, false, 1000, 1100), w);	// no jump
	CHECK_EQ(ReaderFetchPlan::ordered(w, 9, false, 1000, 1100), w);	// not in the list: nothing to wait for

	ReaderFetchPlan::State s;
	s.wanted = {4, 5, 6};
	s.max = 3;
	s.target = 5;
	s.targetAt = 1000;
	s.now = 1100;
	// the target alone: the neighbours do not take the free slots
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{5}));
	// its request out: still no neighbour starts
	s.inFlight = {5};
	CHECK_EQ(ReaderFetchPlan::next(s), std::vector<int>{});
	// in the cache: the preload follows
	s.inFlight = {};
	s.done = {5};
	s.targetIn = true;
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{4, 6}));
	// a failed target is not waited on: the preload can start after it
	s.done = {};
	s.failed = {5};
	s.targetIn = true;
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{4, 6}));
	// 2 s without it: the preload starts anyway
	s = {};
	s.wanted = {4, 5, 6};
	s.max = 3;
	s.target = 5;
	s.targetAt = 1000;
	s.now = 3000;
	CHECK_EQ(ReaderFetchPlan::next(s), (std::vector<int>{4, 5, 6}));
}

// The browser check (design 10's backlog): a source or a page behind Cloudflare's or DDoS-Guard's challenge must say
// so plainly, while an ordinary refusal (a plain 403, nginx's 503, an image) must not be mistaken for one.
static void testBrowserCheck()
{
	// Cloudflare's own header is enough, whatever the case of its name or value.
	CHECK_EQ(detectBrowserCheck(403, {{"cf-mitigated", "challenge"}}, ""), BrowserCheck::Cloudflare);
	CHECK_EQ(detectBrowserCheck(503, {{"CF-Mitigated", " Challenge "}}, ""), BrowserCheck::Cloudflare);
	// Or the markers in the page, beside Cloudflare's own server header.
	CHECK_EQ(detectBrowserCheck(403, {{"server", "cloudflare"}},
		"<!DOCTYPE html><title>Just a moment...</title>"), BrowserCheck::Cloudflare);
	CHECK_EQ(detectBrowserCheck(200, {{"server", "cloudflare"}}, "<script>window._cf_chl_opt={}</script>"),
		BrowserCheck::Cloudflare);
	CHECK_EQ(detectBrowserCheck(403, {{"server", "cloudflare"}},
		"<script src=\"/cdn-cgi/challenge-platform/h/b/orchestrate/chl_page/v1\"></script>"),
		BrowserCheck::Cloudflare);
	// An ordinary Cloudflare-served answer is not a check, header or not.
	CHECK_EQ(detectBrowserCheck(403, {{"server", "cloudflare"}, {"content-type", "text/html"}},
		"<html><body>Forbidden</body></html>"), BrowserCheck::None);
	CHECK_EQ(detectBrowserCheck(200, {{"server", "cloudflare"}, {"content-type", "image/jpeg"}},
		std::string("\xff\xd8\xff\xe0\x00\x10JFIF", 10)), BrowserCheck::None);
	// DDoS-Guard's block page names its own server; its page text is the fallback when a hop hides it.
	CHECK_EQ(detectBrowserCheck(403, {{"server", "ddos-guard"}}, ""), BrowserCheck::DdosGuard);
	CHECK_EQ(detectBrowserCheck(503, {{"Server", "DDoS-Guard"}}, ""), BrowserCheck::DdosGuard);
	CHECK_EQ(detectBrowserCheck(403, {}, "<title>DDoS-Guard</title>"), BrowserCheck::DdosGuard);
	// Ordinary failures are none of these: a plain 403, a 503 from nginx, a PNG.
	CHECK_EQ(detectBrowserCheck(403, {{"server", "nginx"}}, "<html><body>403 Forbidden</body></html>"),
		BrowserCheck::None);
	CHECK_EQ(detectBrowserCheck(503, {{"server", "nginx"}, {"content-type", "text/html"}},
		"<html><head><title>503 Service Temporarily Unavailable</title></head></html>"), BrowserCheck::None);
	CHECK_EQ(detectBrowserCheck(200, {{"content-type", "image/png"}}, std::string("\x89PNG\r\n\x1a\n", 8)),
		BrowserCheck::None);
	// The line both the worker and the reader show; None has no line.
	CHECK_EQ(std::string(browserCheckMessage(BrowserCheck::Cloudflare)),
		std::string("This source asks for a browser check (Cloudflare). Banana Player can't pass it yet."));
	CHECK_EQ(std::string(browserCheckMessage(BrowserCheck::DdosGuard)),
		std::string("This source asks for a browser check (DDoS-Guard). Banana Player can't pass it yet."));
	CHECK_EQ(std::string(browserCheckMessage(BrowserCheck::None)).empty(), true);
}

// 5.4's public-address rule: what a stranger's script may reach. Both sides of every range's boundary, the
// wrappers that embed an IPv4, zones and garbage.
static void testPublicAddress()
{
	for (const char* ip : {"1.0.0.0", "8.8.8.8", "1.1.1.1", "9.255.255.255", "11.0.0.1", "100.63.255.255",
		"100.128.0.0", "126.255.255.255", "128.0.0.1", "172.15.255.255", "172.32.0.1", "192.0.1.0", "192.0.3.0",
		"192.167.1.1", "192.169.1.1", "198.17.255.255", "198.20.0.0", "198.51.99.255", "198.51.101.0",
		"203.0.112.255", "203.0.114.0", "223.255.255.255", "2606:4700::1111", "2001:4860:4860::8888",
		"2001:db7:ffff::1", "2001:db9::1", "100:0:0:1::1", "feff::1", "::2", "::ffff:8.8.8.8", "64:ff9b::808:808",
		"2002:808:808::1", "8.8.8.8%en0", "2606:4700::1111%wlan0"})
	{
		CHECK_EQ(publicAddress(ip), true);
		if (!publicAddress(ip)) fprintf(stderr, "  not public: %s\n", ip);
	}
	for (const char* ip : {"0.0.0.0", "0.0.0.1", "0.255.255.255", "10.0.0.1", "10.255.255.255", "127.0.0.1",
		"127.255.255.255", "169.254.0.1", "169.254.255.255", "172.16.0.1", "172.31.255.255", "192.168.0.0",
		"192.168.255.255", "100.64.0.0", "100.127.255.255", "192.0.0.0", "192.0.0.255", "192.0.2.0", "192.0.2.255",
		"198.18.0.0", "198.19.255.255", "198.51.100.0", "198.51.100.255", "203.0.113.0", "203.0.113.255",
		"224.0.0.0", "231.0.0.0", "239.255.255.255", "240.0.0.0", "255.255.255.255", "::", "::1", "fe80::1",
		"fe80::1%wlan0", "febf::1", "fc00::1", "fdff::1", "ff00::", "ff02::1", "ffff::1", "2001:db8::",
		"2001:db8:ffff:ffff:ffff:ffff:ffff:ffff", "100::", "100::ffff:ffff:ffff:ffff", "64:ff9b::a00:1",
		"64:ff9b::7f00:1", "64:ff9b::c0a8:105", "::ffff:192.168.1.5", "::ffff:127.0.0.1", "::ffff:10.1.1.1",
		"::ffff:0.0.0.0", "::ffff:100.64.0.1", "2002:a00:1::", "2002:7f00:1::", "2002:c0a8:105::"})
	{
		CHECK_EQ(publicAddress(ip), false);
		if (publicAddress(ip)) fprintf(stderr, "  public: %s\n", ip);
	}
	// not an IP literal at all: a name is resolved first, so it is never "public" by itself
	for (const char* ip : {"", "localhost", "evil.com", "192.168.1", "192.168.1.256", "192.168.1.1.1",
		"not an ip", "[::1]", "::1x", " 10.0.0.1", "10.0.0.1 ", "0x7f.0.0.1", "2130706433", "8.8.8.8/32",
		"1.2.3", "fe80::1%"})
	{
		CHECK_EQ(publicAddress(ip), false);
		if (publicAddress(ip)) fprintf(stderr, "  public garbage: %s\n", ip);
	}
}

// the wire form of a Secure DNS packet, written by hand as the answers arrive
static void dohPut16(std::string& s, uint16_t v) { s.push_back((char)(v >> 8)); s.push_back((char)v); }
static void dohPut32(std::string& s, uint32_t v)
{
	s.push_back((char)(v >> 24)); s.push_back((char)(v >> 16)); s.push_back((char)(v >> 8)); s.push_back((char)v);
}
static void dohPutName(std::string& s, const std::string& name)
{
	size_t start = 0;
	for (;;)
	{
		size_t dot = name.find('.', start);
		std::string label = name.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
		s.push_back((char)label.size());
		s += label;
		if (dot == std::string::npos) break;
		start = dot + 1;
	}
	s.push_back('\0');
}
static void dohPutPtr(std::string& s, size_t off)
{
	s.push_back((char)(0xC0 | (off >> 8)));
	s.push_back((char)off);
}

// Secure DNS (Manga settings): the RFC 8484 query — a header asking one question, the name's labels, type and class
static void testDohQuery()
{
	std::vector<uint8_t> q = dohQuery("api.mangadex.org", DOH_TYPE_A, 0x1234);
	CHECK_EQ(q.size(), (size_t)34);
	CHECK_EQ((int)q[0], 0x12);
	CHECK_EQ((int)q[1], 0x34);
	CHECK_EQ((int)q[2], 0x01);	// recursion desired
	CHECK_EQ((int)q[3], 0x00);
	CHECK_EQ((int)q[4], 0);
	CHECK_EQ((int)q[5], 1);		// one question
	CHECK_EQ((int)q[12], 3);
	CHECK_EQ(std::string((const char*)&q[13], 3), std::string("api"));
	CHECK_EQ((int)q[16], 8);
	CHECK_EQ(std::string((const char*)&q[17], 8), std::string("mangadex"));
	CHECK_EQ((int)q[25], 3);
	CHECK_EQ(std::string((const char*)&q[26], 3), std::string("org"));
	CHECK_EQ((int)q[29], 0);	// the root
	CHECK_EQ((int)q[30], 0);
	CHECK_EQ((int)q[31], 1);	// type A
	CHECK_EQ((int)q[32], 0);
	CHECK_EQ((int)q[33], 1);	// class IN
	CHECK_EQ(dohQuery("api.mangadex.org.", DOH_TYPE_A, 0x1234), q);	// the root's dot changes nothing
	CHECK_EQ(dohQuery(std::string(64, 'a'), DOH_TYPE_A, 1).empty(), true);
	CHECK_EQ(dohQuery("", DOH_TYPE_A, 1).empty(), true);
	CHECK_EQ(dohQuery("a..b", DOH_TYPE_A, 1).empty(), true);
}

// an answer with a CNAME chain: www.example.com -> edge.example.net -> cdn.example.org, whose A and AAAA records
// answer, the owners given as compression pointers (what Cloudflare sends)
static void testDohParseCname()
{
	std::string p;
	dohPut16(p, 0x4321);
	dohPut16(p, 0x8180);	// a response, recursion available
	dohPut16(p, 1);
	dohPut16(p, 4);		// two CNAMEs and an address of each family
	dohPut16(p, 0);
	dohPut16(p, 0);
	size_t qoff = p.size();
	dohPutName(p, "www.example.com");
	dohPut16(p, DOH_TYPE_A);
	dohPut16(p, 1);
	std::string edge;
	dohPutName(edge, "edge.example.net");
	std::string cdn;
	dohPutName(cdn, "cdn.example.org");
	dohPutPtr(p, qoff); dohPut16(p, 5); dohPut16(p, 1); dohPut32(p, 120); dohPut16(p, (uint16_t)edge.size());
	size_t eoff = p.size();
	p += edge;
	dohPutPtr(p, eoff); dohPut16(p, 5); dohPut16(p, 1); dohPut32(p, 60); dohPut16(p, (uint16_t)cdn.size());
	size_t coff = p.size();
	p += cdn;
	dohPutPtr(p, coff); dohPut16(p, DOH_TYPE_A); dohPut16(p, 1); dohPut32(p, 30); dohPut16(p, 4);
	p += std::string("\x5d\xb8\xd8\x22", 4);	// 93.184.216.34
	dohPutPtr(p, coff); dohPut16(p, DOH_TYPE_AAAA); dohPut16(p, 1); dohPut32(p, 45); dohPut16(p, 16);
	p += std::string("\x20\x01\x0d\xb8", 4) + std::string(11, '\0') + std::string(1, '\x01');

	DohAnswer a = parseDohAnswer(p, 0x4321, "www.example.com", DOH_TYPE_A);
	CHECK_EQ(a.status, DohAnswer::Ok);
	CHECK_EQ(a.addresses.size(), (size_t)1);
	CHECK_EQ(a.addresses.empty() ? std::string() : a.addresses[0], std::string("93.184.216.34"));
	CHECK_EQ(a.ttl, (uint32_t)30);	// the shortest link of the chain
	// the question says A, so a parser told AAAA refuses it: the query and the answer must be the same question
	CHECK_EQ(parseDohAnswer(p, 0x4321, "www.example.com", DOH_TYPE_AAAA).status, DohAnswer::Malformed);
	// asked as AAAA, the same chain answers with the other address
	std::string p6 = p;
	p6[qoff + 17] = 0;	// (the question's name is 17 bytes: www(4) example(8) com(4) root(1))
	p6[qoff + 18] = 28;
	DohAnswer v6 = parseDohAnswer(p6, 0x4321, "www.example.com", DOH_TYPE_AAAA);
	CHECK_EQ(v6.status, DohAnswer::Ok);
	CHECK_EQ(v6.addresses.size(), (size_t)1);
	CHECK_EQ(v6.addresses.empty() ? std::string() : v6.addresses[0], std::string("2001:db8::1"));
	CHECK_EQ(v6.ttl, (uint32_t)45);
}

// NOERROR with no address: the name exists but has none of that kind (NODATA, not a failure)
static void testDohParseNoRecords()
{
	std::string p;
	dohPut16(p, 0x0102); dohPut16(p, 0x8180); dohPut16(p, 1); dohPut16(p, 0); dohPut16(p, 0); dohPut16(p, 0);
	dohPutName(p, "example.com"); dohPut16(p, DOH_TYPE_A); dohPut16(p, 1);
	DohAnswer a = parseDohAnswer(p, 0x0102, "example.com", DOH_TYPE_A);
	CHECK_EQ(a.status, DohAnswer::NoRecords);
	CHECK_EQ(a.addresses.size(), (size_t)0);
	CHECK_EQ(a.error.empty(), true);
}

// NXDOMAIN: the name isn't there at all
static void testDohParseNxdomain()
{
	std::string p;
	dohPut16(p, 0x1111); dohPut16(p, 0x8183); dohPut16(p, 1); dohPut16(p, 0); dohPut16(p, 0); dohPut16(p, 0);
	dohPutName(p, "gone.example"); dohPut16(p, DOH_TYPE_A); dohPut16(p, 1);
	DohAnswer a = parseDohAnswer(p, 0x1111, "gone.example", DOH_TYPE_A);
	CHECK_EQ(a.status, DohAnswer::NameError);
}

// a cut answer: the truncation bit (what a resolver sets when its packet didn't fit); then a packet shorter than its
// own header, one answering another query, and an A record whose length isn't 4
static void testDohParseTruncated()
{
	std::string p;
	dohPut16(p, 0x2222); dohPut16(p, 0x8380); dohPut16(p, 1); dohPut16(p, 0); dohPut16(p, 0); dohPut16(p, 0);
	CHECK_EQ(parseDohAnswer(p, 0x2222, "example.com", DOH_TYPE_A).status, DohAnswer::Truncated);
	std::string shortPacket("\x22\x22\x83", 3);
	CHECK_EQ(parseDohAnswer(shortPacket, 0x2222, "example.com", DOH_TYPE_A).status, DohAnswer::Malformed);
	std::string p2;
	dohPut16(p2, 0x2222); dohPut16(p2, 0x8180); dohPut16(p2, 1); dohPut16(p2, 0); dohPut16(p2, 0); dohPut16(p2, 0);
	dohPutName(p2, "example.com"); dohPut16(p2, DOH_TYPE_A); dohPut16(p2, 1);
	CHECK_EQ(parseDohAnswer(p2, 0x3333, "example.com", DOH_TYPE_A).status, DohAnswer::Malformed);
	std::string p3;
	dohPut16(p3, 0x4444); dohPut16(p3, 0x8180); dohPut16(p3, 1); dohPut16(p3, 1); dohPut16(p3, 0); dohPut16(p3, 0);
	size_t qoff = p3.size();
	dohPutName(p3, "bad.example"); dohPut16(p3, DOH_TYPE_A); dohPut16(p3, 1);
	dohPutPtr(p3, qoff); dohPut16(p3, DOH_TYPE_A); dohPut16(p3, 1); dohPut32(p3, 10); dohPut16(p3, 5);
	p3 += std::string("\x01\x02\x03\x04\x05", 5);
	CHECK_EQ(parseDohAnswer(p3, 0x4444, "bad.example", DOH_TYPE_A).status, DohAnswer::Malformed);
}

// the cache: names lowercased, the TTL capped, a zero TTL not kept, and an entry gone at its expiry
static void testDohWantedFor()
{
	// public names go through DoH; literals and names only the local network knows keep the system's lookup
	CHECK_EQ(dohWantedFor("https://api.mangadex.org/manga"), true);
	CHECK_EQ(dohWantedFor("https://user:pw@komga.example.com:25600/api"), true);
	CHECK_EQ(dohWantedFor("http://192.168.1.20:25600/api"), false);
	CHECK_EQ(dohWantedFor("http://[fd00::2]:8080/"), false);
	CHECK_EQ(dohWantedFor("http://nas.local:25600/"), false);
	CHECK_EQ(dohWantedFor("http://NAS.LAN/opds"), false);
	CHECK_EQ(dohWantedFor("http://nas/opds"), false);
	CHECK_EQ(dohWantedFor("http://kavita.home.arpa/api"), false);
}

static void testDohCache()
{
	DohCache c;
	std::vector<std::string> out;
	c.put("Example.COM", DOH_TYPE_A, {"1.2.3.4"}, 120, 100.0);
	CHECK_EQ(c.size(), (size_t)1);
	CHECK_EQ(c.get("example.com", DOH_TYPE_A, 100.5, out), true);
	CHECK_EQ(out.size(), (size_t)1);
	CHECK_EQ(out.empty() ? std::string() : out[0], std::string("1.2.3.4"));
	out.clear();
	CHECK_EQ(c.get("example.com", DOH_TYPE_A, 220.1, out), false);
	c.put("example.com", DOH_TYPE_AAAA, {"2606:4700::1111"}, 9000, 0.0);
	CHECK_EQ(c.get("example.com", DOH_TYPE_AAAA, 299.0, out), true);
	out.clear();
	CHECK_EQ(c.get("example.com", DOH_TYPE_AAAA, 301.0, out), false);	// kMaxTtl, not the answer's 9000
	c.put("zero.example", DOH_TYPE_A, {"1.2.3.5"}, 0, 0.0);
	CHECK_EQ(c.get("zero.example", DOH_TYPE_A, 0.0, out), false);
	c.put("empty.example", DOH_TYPE_A, {}, 120, 0.0);
	CHECK_EQ(c.size(), (size_t)2);
	c.clear();
	CHECK_EQ(c.size(), (size_t)0);
}

// the servers' catalogue: the requests a Komga, Kavita or OPDS server is asked with, and the same answers read
// back into the shapes a source script returns (every body here is canned and invented, the way they are written)
static void testMangaRemote()
{
	MangaServer k;
	k.kind = "komga";
	k.name = "Home Komga";
	k.url = "http://komga.lan:25600/";	// trailing slash and all: joining is the model's job
	k.user = "reader";
	auto hdr = [](const RemoteRequest& r, const std::string& n)
	{
		for (const std::pair<std::string, std::string>& h : r.headers)
			if (h.first == n) return h.second;
		return std::string();
	};

	// Basic auth as RFC 7617 writes it, base64 over "user:password"; no user, no header — and never a header for
	// Kavita, whose OPDS url carries the api key in its path
	CHECK_EQ(remoteAuth(k, "s3cret", "http://komga.lan:25600/api/v1/libraries").headers.size(), (size_t)2);
	CHECK_EQ(hdr(remoteAuth(k, "s3cret", "u"), "Authorization"), std::string("Basic cmVhZGVyOnMzY3JldA=="));
	CHECK_EQ(hdr(remoteAuth(k, "s3cret", "u"), "Accept"), std::string("application/json"));
	MangaServer guest = k;
	guest.user = "";
	RemoteRequest g = remoteAuth(guest, "pw", "u");
	CHECK_EQ(g.headers.size(), (size_t)1);
	CHECK_EQ(hdr(g, "Authorization"), std::string(""));
	MangaServer kav;
	kav.kind = "kavita";
	kav.name = "Kavita";
	kav.url = "https://kavita.lan:5000/api/Opds/9c3f0a61be/";
	kav.user = "tony";
	RemoteRequest ka = remoteAuth(kav, "ignored", kav.url);
	CHECK_EQ(ka.headers.size(), (size_t)1);	// the key is in the url, so the password is never sent
	CHECK_EQ(hdr(ka, "Accept"), std::string("application/atom+xml"));

	// every Komga request the model builds
	CHECK_EQ(remoteKomgaLibraries(k, "s3cret").url, std::string("http://komga.lan:25600/api/v1/libraries"));
	CHECK_EQ(remoteKomgaSeries(k, "", "manga", 2).url, std::string(
		"http://komga.lan:25600/api/v1/series?library_id=manga&page=2&size=40&sort=metadata.titleSort"));
	// the search text is escaped: a "&" in a query is the server's separator, not part of the text
	CHECK_EQ(remoteKomgaSearch(k, "", "Night & Day 10", 0).url, std::string(
		"http://komga.lan:25600/api/v1/series?search=Night%20%26%20Day%2010&page=0&size=40"));
	CHECK_EQ(remoteKomgaBooks(k, "", "s7", 1).url, std::string(
		"http://komga.lan:25600/api/v1/series/s7/books?page=1&size=100&sort=metadata.numberSort"));
	RemoteRequest pg = remoteKomgaPage(k, "s3cret", "b7", 1);	// Komga's own page numbers start at 1
	CHECK_EQ(pg.url, std::string("http://komga.lan:25600/api/v1/books/b7/pages/1"));
	CHECK_EQ(hdr(pg, "Accept"), std::string("image/*"));	// a page is a picture whatever the api answers with
	CHECK_EQ(hdr(pg, "Authorization"), std::string("Basic cmVhZGVyOnMzY3JldA=="));
	CHECK_EQ(remoteKomgaPage(k, "", "b7", 0).url, std::string(""));	// below the first page is not a request
	CHECK_EQ(remoteKomgaSeriesCover(k, "", "s7").url, std::string("http://komga.lan:25600/api/v1/series/s7/thumbnail"));
	CHECK_EQ(hdr(remoteKomgaSeriesCover(k, "", "s7"), "Accept"), std::string("image/*"));
	CHECK_EQ(remoteKomgaBookCover(k, "", "b7").url, std::string("http://komga.lan:25600/api/v1/books/b7/thumbnail"));
	// the same server's OPDS face hangs under its url; the other kinds are stored as their OPDS url
	RemoteRequest ks = remoteOpdsStart(k, "");
	CHECK_EQ(ks.url, std::string("http://komga.lan:25600/opds/v1.2"));
	CHECK_EQ(hdr(ks, "Accept"), std::string("application/atom+xml"));
	RemoteRequest os = remoteOpdsStart(kav, "");
	CHECK_EQ(os.url, kav.url);

	// the libraries answer, which is a bare array, into folders — and the paged shape through the same door
	const std::string libs = R"([
		{"id":"lib-manga","name":"Manga","mediaType":"MANGA"},
		{"id":"lib-comics","name":"Comics","mediaType":"COMICS"}
	])";
	RemoteList folders;
	CHECK_EQ(remoteKomgaLibraryList(libs, folders), true);
	CHECK_EQ(folders.items.size(), (size_t)2);
	CHECK_EQ(folders.items[0].key, std::string("lib-manga"));
	CHECK_EQ(folders.items[0].title, std::string("Manga"));
	CHECK_EQ(folders.items[0].folder, true);
	CHECK_EQ(folders.items[0].cover, std::string(""));	// Komga offers no library thumbnails
	CHECK_EQ(folders.more, false);
	CHECK_EQ(remoteKomgaLibraryList(R"({"content":[{"id":"l","name":"One"}],"totalPages":1})", folders), true);
	CHECK_EQ(folders.items.size(), (size_t)1);
	CHECK_EQ(remoteKomgaLibraryList("nonsense", folders), false);

	// a page of series: keys, thumbnail urls, and whether a page follows
	const std::string series = R"({
		"content":[
			{"id":"SERIES1","name":"Paper Lanterns","booksCount":12,"deleted":false,
			 "metadata":{"title":"Paper Lanterns","titleSort":"paper lanterns","status":"ONGOING"}},
			{"id":"SERIES2","name":"","metadata":{"title":"Quiet Hours"}}
		],
		"page":0,"size":40,"totalElements":61,"totalPages":3
	})";
	RemoteList list;
	CHECK_EQ(remoteKomgaSeriesList(k.url, series, 0, list), true);
	CHECK_EQ(list.items.size(), (size_t)2);
	CHECK_EQ(list.items[0].key, std::string("SERIES1"));
	CHECK_EQ(list.items[1].title, std::string("Quiet Hours"));	// a nameless item shows its metadata title
	CHECK_EQ(list.items[0].cover, std::string("http://komga.lan:25600/api/v1/series/SERIES1/thumbnail"));
	CHECK_EQ(list.items[0].folder, false);
	CHECK_EQ(list.more, true);		// three pages, and this was the first of them
	CHECK_EQ(list.next, std::string(""));	// Komga pages by number: the caller asks for page 1
	CHECK_EQ(remoteKomgaSeriesList(k.url, series, 2, list), true);
	CHECK_EQ(list.more, false);		// the last page, fetched
	CHECK_EQ(remoteKomgaSeriesList(k.url, R"({"nope":1})", 0, list), false);
	CHECK_EQ(remoteKomgaSeriesList(k.url, "[]", 0, list), false);	// not one of Komga's paged answers

	// a page of books: chapters keyed by their ids, numbered, with the page count the media reports —
	// an object in older Komga's answers, an array of files in newer ones
	const std::string books = R"({
		"content":[
			{"id":"BOOK1","seriesId":"SERIES1","name":"Chapter 1 - First Light","number":1,"numberSort":1,
			 "media":{"size":1024,"pages":24,"mediaType":"IMAGE"}},
			{"id":"BOOK2","name":"Story Bridge","number":10.5,"numberSort":10.5,"media":[{"pagesCount":31}]},
			{"id":"BOOK3","name":"Chapter 7.5","metadata":{"number":"7.5"}}
		],
		"totalPages":2
	})";
	std::vector<RemoteChapter> chapters;
	bool more = false;
	CHECK_EQ(remoteKomgaChapterList(books, 0, chapters, more), true);
	CHECK_EQ(chapters.size(), (size_t)3);
	CHECK_EQ(chapters[0].key, std::string("BOOK1"));
	CHECK_EQ(chapters[0].name, std::string("Chapter 1 - First Light"));
	CHECK_EQ(chapters[0].number, 1.0);
	CHECK_EQ(chapters[0].pages, 24);
	CHECK_EQ(chapters[1].number, 10.5);
	CHECK_EQ(chapters[1].pages, 31);
	CHECK_EQ(chapters[2].number, 7.5);	// no sort value from the server: the number the name carries
	CHECK_EQ(chapters[2].pages, -1);	// and no media at all: unknown, not zero
	CHECK_EQ(more, true);
	CHECK_EQ(remoteKomgaChapterList(books, 1, chapters, more), true);
	CHECK_EQ(more, false);

	// an OPDS navigation feed: folders whose keys are absolute, whatever shape the hrefs came in, and the
	// feed's own next link
	const std::string nav = R"NAV(<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <id>urn:opds:root</id>
  <title>The Lantern Shelf</title>
  <link rel="search" type="application/opensearchdescription+xml" href="/opds/search.xml"/>
  <link rel="next" type="application/atom+xml;profile=opds-catalog" href="/opds/shelves?page=2"/>
  <entry>
    <id>urn:shelf:comics</id>
    <title>Comics</title>
    <link rel="subsection" type="application/atom+xml;profile=opds-catalog;kind=navigation" href="opds/shelf/comics"/>
    <link rel="http://opds-spec.org/image" type="image/jpeg" href="opds/covers/comics.jpg"/>
  </entry>
  <entry>
    <id>urn:shelf:manga</id>
    <title>Manga</title>
    <link rel="subsection" type="application/atom+xml;profile=opds-catalog;kind=navigation" href="/opds/shelf/manga"/>
  </entry>
  <entry>
    <id>urn:about</id>
    <title>An entry that opens nothing</title>
  </entry>
</feed>
)NAV";
	RemoteList shelves;
	CHECK_EQ(remoteOpdsList("https://books.lan/opds", nav, shelves), true);
	CHECK_EQ(shelves.items.size(), (size_t)2);	// the entry with neither a way down nor a way to read is dropped
	CHECK_EQ(shelves.items[0].folder, true);
	CHECK_EQ(shelves.items[0].key, std::string("https://books.lan/opds/shelf/comics"));
	CHECK_EQ(shelves.items[0].cover, std::string("https://books.lan/opds/covers/comics.jpg"));
	CHECK_EQ(shelves.items[1].key, std::string("https://books.lan/opds/shelf/manga"));
	CHECK_EQ(shelves.items[1].cover, std::string(""));
	CHECK_EQ(shelves.more, true);
	CHECK_EQ(shelves.next, std::string("https://books.lan/opds/shelves?page=2"));
	CHECK_EQ(remoteOpdsList("https://books.lan/opds", "<html>the server's error page</html>", shelves), false);

	// an acquisition feed: a PSE chapter streams its pages, a plain one hands a whole CBZ, a shelf isn't one
	const std::string acq = R"ACQ(<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:pse="http://vaemendis.net/opds-pse/ns">
  <id>urn:series:paperlanterns</id>
  <entry>
    <id>urn:chapter:1</id>
    <title>Chapter 1</title>
    <link rel="http://opds-spec.org/acquisition" type="application/vnd.comicbook+zip" href="/files/ch1.cbz"/>
    <link rel="http://vaemendis.net/opds-pse/stream" type="image/jpeg"
          href="/opds/series/7/ch/1/{pageNumber}?width={maxWidth}" pse:count="3"/>
  </entry>
  <entry>
    <id>urn:chapter:2</id>
    <title>Chapter 2 - The Night Market</title>
    <link rel="http://opds-spec.org/acquisition" type="application/vnd.comicbook+zip" href="files/ch2.cbz"/>
  </entry>
  <entry>
    <id>urn:series:other</id>
    <title>Another series</title>
    <link rel="subsection" type="application/atom+xml;profile=opds-catalog;kind=acquisition" href="/opds/series/9"/>
  </entry>
</feed>
)ACQ";
	std::vector<RemoteChapter> ops;
	CHECK_EQ(remoteOpdsChapters("https://books.lan/opds/series/7", acq, ops), true);
	CHECK_EQ(ops.size(), (size_t)2);	// the shelf was skipped
	CHECK_EQ(ops[0].name, std::string("Chapter 1"));
	CHECK_EQ(ops[0].number, 1.0);
	CHECK_EQ(ops[0].pages, 3);	// the stream's own count
	CHECK_EQ(ops[0].key, std::string("https://books.lan/opds/series/7/ch/1/{pageNumber}?width={maxWidth}"));
	CHECK_EQ(ops[0].url, std::string("https://books.lan/files/ch1.cbz"));	// the file it can also be downloaded as
	std::vector<std::string> pageUrls = remoteOpdsPageUrls(ops[0], 1024);
	CHECK_EQ(pageUrls.size(), (size_t)3);	// PSE numbers its pages from 0
	CHECK_EQ(pageUrls[0], std::string("https://books.lan/opds/series/7/ch/1/0?width=1024"));
	CHECK_EQ(pageUrls[2], std::string("https://books.lan/opds/series/7/ch/1/2?width=1024"));
	CHECK_EQ(ops[1].url, std::string("https://books.lan/opds/series/files/ch2.cbz"));	// relative: resolved in the feed's own folder
	CHECK_EQ(ops[1].pages, -1);	// no stream: a whole file to download
	CHECK_EQ(remoteOpdsPageUrls(ops[1], 1024).size(), (size_t)0);
	CHECK_EQ(ops[1].number, 2.0);	// OPDS carries no number: the name is all there is
	// the same feed read as a list: chapters become items, and the shelf a folder
	RemoteList mixed;
	CHECK_EQ(remoteOpdsList("https://books.lan/opds/series/7", acq, mixed), true);
	CHECK_EQ(mixed.items.size(), (size_t)3);
	CHECK_EQ(mixed.items[0].folder, false);
	CHECK_EQ(mixed.items[0].key, std::string("https://books.lan/files/ch1.cbz"));
	CHECK_EQ(mixed.items[2].folder, true);
	CHECK_EQ(mixed.items[2].key, std::string("https://books.lan/opds/series/9"));

	// search: the OpenSearch description behind the feed's search link carries the query template, escaped
	// entities and all, and a parameter separator of "&" means a query with a "&" must not smuggle one in
	const std::string desc = R"OSC(<?xml version="1.0" encoding="utf-8"?>
<OpenSearchDescription xmlns="http://a9.com/-/spec/opensearch/1.1/">
  <ShortName>Lantern search</ShortName>
  <Url type="application/opensearchdescription+xml" rel="self" template="https://books.lan/opds/search.xml"/>
  <Url type="application/atom+xml" template="/opds/search?query={searchTerms}&amp;size=20"/>
</OpenSearchDescription>
)OSC";
	MangaServer op;
	op.kind = "opds";
	op.name = "Shelf OPDS";
	op.url = "https://books.lan/opds";
	op.user = "tony";
	RemoteRequest sq = remoteOpdsSearch(op, "hunter2", "https://books.lan/opds/search.xml", desc, "Night & Day");
	CHECK_EQ(sq.url, std::string("https://books.lan/opds/search?query=Night%20%26%20Day&size=20"));
	CHECK_EQ(hdr(sq, "Authorization"), std::string("Basic dG9ueTpodW50ZXIy"));
	CHECK_EQ(hdr(sq, "Accept"), std::string("application/atom+xml"));	// a feed of results, even from Kavita
	const std::string descPct =
		"<OpenSearchDescription><Url template=\"s?q=%7BsearchTerms%7D\"/></OpenSearchDescription>";
	CHECK_EQ(remoteOpdsSearch(op, "", "http://h/opds/search.xml", descPct, "a b").url,
	         std::string("http://h/opds/s?q=a%20b"));
	// a description that holds no query template is no search: the request asks for nothing
	CHECK_EQ(remoteOpdsSearch(op, "", "http://h/s.xml", "<OpenSearchDescription/>", "x").url, std::string(""));
}

// the comic servers the reader reads from: added, changed, removed and kept in a file; the password is sealed, so
// the file never holds it in plain text
static void testMangaServers()
{
	char tmpl[] = "/tmp/bp-manga-servers-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made;
	std::string state = root + "/state";
	std::string file = state + "/manga/servers.tsv";

	MangaServerStore st;
	CHECK_EQ(st.load(state), true);		// nothing there yet: an empty store
	CHECK_EQ(st.list().size(), size_t(0));
	CHECK_EQ(MangaServerStore().load(""), false);	// nowhere to keep them
	int v = st.version();

	// a server added
	MangaServer k;
	k.kind = "komga";
	k.name = "Komga";
	k.url = "http://komga.local:25600";
	k.user = "reader";
	std::string kid = st.add(k);
	CHECK_EQ(st.version() > v, true);	// every change grows the version
	CHECK_EQ(kid.size(), (size_t)8);
	CHECK_EQ(kid.find_first_not_of("0123456789abcdef"), std::string::npos);
	CHECK_EQ(st.find("nope") == nullptr, true);
	const MangaServer* found = st.find(kid);
	CHECK_EQ(found != nullptr, true);
	if (found)
	{
		CHECK_EQ(found->kind, std::string("komga"));
		CHECK_EQ(found->name, std::string("Komga"));
		CHECK_EQ(found->url, std::string("http://komga.local:25600"));
		CHECK_EQ(found->user, std::string("reader"));
		CHECK_EQ(found->hasPassword(), false);
	}

	// the password is sealed, never kept in plain text
	v = st.version();
	CHECK_EQ(st.setPassword(kid, "s3cret"), true);
	CHECK_EQ(st.version() > v, true);
	CHECK_EQ(st.password(kid), std::string("s3cret"));
	CHECK_EQ(st.find(kid)->hasPassword(), true);
	CHECK_EQ(st.setPassword("nope", "x"), false);	// no such server
	CHECK_EQ(st.password("nope"), std::string(""));

	// a second one, and the list is by name
	MangaServer o;
	o.kind = "opds";
	o.name = "Aardvark OPDS";
	o.url = "https://books.example.org/opds";
	std::string oid = st.add(o);
	CHECK_EQ(oid.size(), (size_t)8);
	CHECK_EQ(st.list().size(), size_t(2));
	std::vector<MangaServer> ls = st.list();
	CHECK_EQ(ls[0].name, std::string("Aardvark OPDS"));
	CHECK_EQ(ls[1].name, std::string("Komga"));

	// changed
	v = st.version();
	MangaServer changed = *st.find(oid);
	changed.name = "Zebra OPDS";
	CHECK_EQ(st.update(changed), true);
	CHECK_EQ(st.version() > v, true);
	CHECK_EQ(st.list()[1].name, std::string("Zebra OPDS"));
	CHECK_EQ(st.find(oid)->name, std::string("Zebra OPDS"));
	// a change that knows nothing of the password doesn't throw it away
	CHECK_EQ(st.password(kid), std::string("s3cret"));
	CHECK_EQ(st.update(MangaServer()), false);	// no id, nothing to change

	// the kinds and the names we refuse
	MangaServer bad;
	bad.kind = "samba";
	bad.name = "NAS";
	bad.url = "http://nas.local";
	CHECK_EQ(st.add(bad), std::string(""));
	bad.kind = "komga";
	bad.name = "";
	CHECK_EQ(st.add(bad), std::string(""));
	bad.name = std::string(41, 'x');
	CHECK_EQ(st.add(bad), std::string(""));
	bad.name = std::string(40, 'x');
	std::string longName = st.add(bad);
	CHECK_EQ(longName.size(), (size_t)8);	// 40 characters is a name
	st.remove(longName);
	bad.name = "Tab\there";
	CHECK_EQ(st.add(bad), std::string(""));
	// the urls we refuse
	bad.name = "Bad url";
	for (const char* u : {"ftp://nas.local", "http://", "http://ho st/", "http://nas.local:port/", "/nas",
			      "nas.local", "http://na s.local"})
	{
		bad.url = u;
		CHECK_EQ(st.add(bad), std::string(""));
	}
	bad.url = "http://nas.local/" + std::string(2048 - 17, 'x');
	std::string longUrl = st.add(bad);
	CHECK_EQ(longUrl.size(), (size_t)8);	// 2048 characters is a url
	st.remove(longUrl);
	bad.url = "http://nas.local/" + std::string(2048 - 16, 'x');
	CHECK_EQ(st.add(bad), std::string(""));	// one more is too long
	CHECK_EQ(st.list().size(), size_t(2));	// none of them was kept

	// credentials in a url are taken out of it: they are never kept
	CHECK_EQ(isMangaServerUrl("http://reader:hunter2@nas.local/"), false);
	CHECK_EQ(withoutUrlCredentials("http://reader:hunter2@nas.local/x"), std::string("http://nas.local/x"));
	CHECK_EQ(withoutUrlCredentials("http://nas.local/x"), std::string("http://nas.local/x"));
	MangaServer c;
	c.kind = "kavita";
	c.name = "Kavita";
	c.url = "http://reader:hunter2@kavita.local:5000/kavita";
	std::string cid = st.add(c);
	CHECK_EQ(cid.size(), (size_t)8);
	const MangaServer* cs = st.find(cid);
	CHECK_EQ(cs != nullptr, true);
	if (cs)
	{
		CHECK_EQ(cs->url, std::string("http://kavita.local:5000/kavita"));
		CHECK_EQ(cs->url.find('@'), std::string::npos);
	}

	// saved and read back
	CHECK_EQ(st.save(), true);
	std::string text;
	{
		std::ifstream f(file);
		std::stringstream ss;
		ss << f.rdbuf();
		text = ss.str();
	}
	CHECK_EQ(text.find("s3cret") == std::string::npos, true);	// never in plain text
	CHECK_EQ(text.find("hunter2") == std::string::npos, true);	// and never in the url
	CHECK_EQ(text.find("v1:") != std::string::npos, true);	// the sealed one is there
	CHECK_EQ(text.find("komga.local:25600") != std::string::npos, true);
	MangaServerStore st2;
	CHECK_EQ(st2.load(state), true);
	CHECK_EQ(st2.list().size(), size_t(3));
	const MangaServer* back = st2.find(kid);
	CHECK_EQ(back != nullptr, true);
	if (back)
	{
		CHECK_EQ(back->kind, std::string("komga"));
		CHECK_EQ(back->name, std::string("Komga"));
		CHECK_EQ(back->url, std::string("http://komga.local:25600"));
		CHECK_EQ(back->user, std::string("reader"));
		CHECK_EQ(back->hasPassword(), true);
	}
	CHECK_EQ(st2.password(kid), std::string("s3cret"));	// and it opens again
	CHECK_EQ(st2.find(cid)->url, std::string("http://kavita.local:5000/kavita"));
	CHECK_EQ(st2.find(oid)->name, std::string("Zebra OPDS"));

	// a broken line is skipped; the rest of the file loads
	std::string broken = root + "/broken";
	mkdir(broken.c_str(), 0755);
	mkdir((broken + "/manga").c_str(), 0755);
	{
		std::ofstream f(broken + "/manga/servers.tsv");
		f << "# banana-player manga servers v1\n";
		f << "aaaa1111\tkomga\tKomga\thttp://komga.local:25600\treader\t\n";
		f << "this line has no fields\n";
		f << "bbbb2222\tmamba\tWrong kind\thttp://nas.local/\t\t\n";
		f << "cccc3333\tkomga\t\t\thttp://nas.local/\t\t\n";	// no name
		f << "dddd4444\tkomga\tWith creds\thttp://u:p@nas.local/\t\t\n";	// credentials in a url
		f << "eeee5555\topds\tExtra\thttps://books.example.org/opds\t\tcolumns\ta\tlater\n";	// a later version's columns
	}
	MangaServerStore st3;
	CHECK_EQ(st3.load(broken), true);
	CHECK_EQ(st3.list().size(), size_t(2));
	CHECK_EQ(st3.find("aaaa1111") != nullptr, true);
	CHECK_EQ(st3.find("bbbb2222") == nullptr, true);
	CHECK_EQ(st3.find("cccc3333") == nullptr, true);
	CHECK_EQ(st3.find("dddd4444") == nullptr, true);
	CHECK_EQ(st3.find("eeee5555") != nullptr, true);

	// removed
	v = st.version();
	st.remove(kid);
	CHECK_EQ(st.version() > v, true);
	CHECK_EQ(st.find(kid) == nullptr, true);
	CHECK_EQ(st.list().size(), size_t(2));
	MangaServerStore st4;
	CHECK_EQ(st4.load(state), true);
	CHECK_EQ(st4.list().size(), size_t(2));	// and it stays gone in the file

	// the folders are gone again
	unlink(file.c_str());
	unlink((state + "/manga/servers.key").c_str());
	rmdir((state + "/manga").c_str());
	rmdir(state.c_str());
	unlink((broken + "/manga/servers.tsv").c_str());
	unlink((broken + "/manga/servers.key").c_str());
	rmdir((broken + "/manga").c_str());
	rmdir(broken.c_str());
	rmdir(root.c_str());
}

// Kavita's api key: it lives sealed and nowhere else. An address holding it is split into {key} and the sealed
// password (and an old saved one is migrated on load), requests put it back only when they are built, and every
// answer has it turned back into {key} before anything reads it, so ids, hrefs and page urls never carry it
static void testMangaKavitaKey()
{
	char tmpl[] = "/tmp/bp-manga-kavita-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made, state = root + "/state", file = state + "/manga/servers.tsv";
	auto readFile = [](const std::string& path)
	{
		std::ifstream f(path);
		std::stringstream ss;
		ss << f.rdbuf();
		return ss.str();
	};

	MangaServerStore st;
	CHECK_EQ(st.load(state), true);

	// an address as Kavita prints it (its own "Opds" spelling): the key comes out and {key} takes its place
	const std::string key = "9c3f0a61be";
	MangaServer k;
	k.kind = "kavita";
	k.name = "Kavita";
	k.url = "https://kavita.lan:5000/api/Opds/" + key + "/";
	std::string kid = st.add(k);
	CHECK_EQ(kid.size(), (size_t)8);
	const MangaServer* saved = st.find(kid);
	CHECK_EQ(saved != nullptr, true);
	if (saved)
	{
		CHECK_EQ(saved->url, std::string("https://kavita.lan:5000/api/Opds/{key}/"));
		CHECK_EQ(saved->url.find(key), std::string::npos);
		CHECK_EQ(saved->hasPassword(), true);
	}
	CHECK_EQ(st.password(kid), key);	// and it opens again as the sealed password
	std::string text = readFile(file);
	CHECK_EQ(text.find(key) == std::string::npos, true);	// never in plain text, never in the url
	CHECK_EQ(text.find("{key}") != std::string::npos, true);
	CHECK_EQ(text.find("v1:") != std::string::npos, true);

	// a key typed in the form's API key field, with an address that has none: Kavita's OPDS path is where it goes
	MangaServer t;
	t.kind = "kavita";
	t.name = "Typed key";
	t.url = "https://kavita.lan:5000";
	std::string tid = st.add(t);
	CHECK_EQ(tid.size(), (size_t)8);
	CHECK_EQ(st.find(tid)->url, std::string("https://kavita.lan:5000/api/opds/{key}"));
	CHECK_EQ(st.setPassword(tid, "typedkey123"), true);
	CHECK_EQ(st.password(tid), std::string("typedkey123"));
	// the endpoint without a key takes one too; any other address is left alone
	MangaServer e;
	e.kind = "kavita";
	e.name = "Endpoint";
	e.url = "https://kavita.lan:5000/api/opds/";
	std::string eid = st.add(e);
	CHECK_EQ(st.find(eid)->url, std::string("https://kavita.lan:5000/api/opds/{key}"));
	MangaServer other;
	other.kind = "kavita";
	other.name = "Elsewhere";
	other.url = "https://kavita.lan:5000/kavita";
	std::string oid = st.add(other);
	CHECK_EQ(st.find(oid)->url, std::string("https://kavita.lan:5000/kavita"));

	// requests: {key} becomes the opened key, only in the url, and never a header
	MangaServer req = *st.find(kid);
	std::string pw = st.password(kid);
	RemoteRequest rq = remoteAuth(req, pw, req.url);
	CHECK_EQ(rq.url, std::string("https://kavita.lan:5000/api/Opds/" + key + "/"));
	CHECK_EQ(rq.headers.size(), (size_t)1);
	CHECK_EQ(remoteOpdsStart(req, pw).url, rq.url);
	CHECK_EQ(remoteWithKey(req, pw, "https://h/api/opds/{key}/x"), std::string("https://h/api/opds/" + key + "/x"));
	MangaServer komga = req;
	komga.kind = "komga";
	CHECK_EQ(remoteWithKey(komga, pw, "https://h/{key}"), std::string("https://h/{key}"));	// another kind's url
	CHECK_EQ(remoteWithKey(req, "", "https://h/{key}"), std::string("https://h/{key}"));	// nothing to put in

	// every Kavita answer repeats the address, key and all: the key is {key} before a parser reads the body
	const std::string nav = R"NAV(<feed xmlns="http://www.w3.org/2005/Atom">
  <id>urn:kavita:opds:9c3f0a61be</id>
  <link rel="next" href="https://kavita.lan:5000/api/Opds/9c3f0a61be/libraries?page=2"/>
  <entry>
    <id>urn:kavita:series:11</id>
    <title>Paper Lanterns</title>
    <link rel="subsection" type="application/atom+xml;profile=opds-catalog;kind=navigation"
          href="https://kavita.lan:5000/api/Opds/9c3f0a61be/series/11"/>
    <link rel="http://opds-spec.org/image" type="image/jpeg"
          href="https://kavita.lan:5000/api/Opds/9c3f0a61be/series/11/cover.jpg"/>
  </entry>
</feed>)NAV";
	std::string clean = remoteWithoutKey(req, pw, nav);
	CHECK_EQ(clean.find(key), std::string::npos);
	CHECK_EQ(clean.find("{key}") != std::string::npos, true);
	RemoteList list;
	CHECK_EQ(remoteOpdsList("https://kavita.lan:5000/api/Opds/{key}/", clean, list), true);
	CHECK_EQ(list.items.size(), (size_t)1);
	CHECK_EQ(list.items[0].key, std::string("https://kavita.lan:5000/api/Opds/{key}/series/11"));
	CHECK_EQ(list.items[0].cover, std::string("https://kavita.lan:5000/api/Opds/{key}/series/11/cover.jpg"));
	CHECK_EQ(list.next, std::string("https://kavita.lan:5000/api/Opds/{key}/libraries?page=2"));

	// a chapter's stream template keeps {key} too; the reader's page urls get the key back only when the request is
	// built (ui_manga_servers.cpp's chapter open does what remoteWithKey does here)
	const std::string acq = R"ACQ(<feed xmlns="http://www.w3.org/2005/Atom" xmlns:pse="http://vaemendis.net/opds-pse/ns">
  <entry>
    <id>urn:kavita:chapter:1</id>
    <title>Chapter 1</title>
    <link rel="http://vaemendis.net/opds-pse/stream" type="image/jpeg"
          href="https://kavita.lan:5000/api/Opds/9c3f0a61be/series/11/ch/1/{pageNumber}?width={maxWidth}" pse:count="2"/>
  </entry>
</feed>)ACQ";
	std::vector<RemoteChapter> chapters;
	CHECK_EQ(remoteOpdsChapters("https://kavita.lan:5000/api/Opds/{key}/series/11",
		remoteWithoutKey(req, pw, acq), chapters), true);
	CHECK_EQ(chapters.size(), (size_t)1);
	CHECK_EQ(chapters[0].key, std::string(
		"https://kavita.lan:5000/api/Opds/{key}/series/11/ch/1/{pageNumber}?width={maxWidth}"));
	std::vector<std::string> pages = remoteOpdsPageUrls(chapters[0], 640);
	CHECK_EQ(pages.size(), (size_t)2);
	CHECK_EQ(pages[0], std::string("https://kavita.lan:5000/api/Opds/{key}/series/11/ch/1/0?width=640"));
	CHECK_EQ(pages[0].find(key), std::string::npos);
	CHECK_EQ(remoteWithKey(req, pw, pages[0]),
		std::string("https://kavita.lan:5000/api/Opds/" + key + "/series/11/ch/1/0?width=640"));
	// the key never reaches a body that isn't Kavita's, and a body with no key to hide comes back as it came
	CHECK_EQ(remoteWithoutKey(komga, pw, nav), nav);
	CHECK_EQ(remoteWithoutKey(req, "", nav), nav);

	// an old saved server whose url still holds the key is migrated when the store loads: sealed, and written back
	std::string old = root + "/old";
	mkdir(old.c_str(), 0755);
	mkdir((old + "/manga").c_str(), 0755);
	{
		std::ofstream f(old + "/manga/servers.tsv");
		f << "# banana-player manga servers v1\n";
		f << "aaaa1111\tkavita\tOld Kavita\thttps://kavita.lan:5000/api/opds/0ldk3y/\t\t\n";
	}
	MangaServerStore migrated;
	CHECK_EQ(migrated.load(old), true);
	const MangaServer* m = migrated.find("aaaa1111");
	CHECK_EQ(m != nullptr, true);
	if (m)
	{
		CHECK_EQ(m->url, std::string("https://kavita.lan:5000/api/opds/{key}/"));
		CHECK_EQ(m->url.find("0ldk3y"), std::string::npos);
	}
	CHECK_EQ(migrated.password("aaaa1111"), std::string("0ldk3y"));
	std::string back = readFile(old + "/manga/servers.tsv");
	CHECK_EQ(back.find("0ldk3y") == std::string::npos, true);
	CHECK_EQ(back.find("{key}") != std::string::npos, true);
	CHECK_EQ(back.find("v1:") != std::string::npos, true);

	unlink(file.c_str());
	unlink((state + "/manga/servers.key").c_str());
	rmdir((state + "/manga").c_str());
	rmdir(state.c_str());
	unlink((old + "/manga/servers.tsv").c_str());
	unlink((old + "/manga/servers.key").c_str());
	rmdir((old + "/manga").c_str());
	rmdir(old.c_str());
	rmdir(root.c_str());
}

// bp.html for the source scripts (docs/design/manga.md 5.2): parse a page, find nodes by CSS, read them
static void testHtmlDoc()
{
	HtmlDoc doc;
	CHECK_EQ(doc.parse(
		"<!DOCTYPE html><html><head><title>Manga &amp; More</title>"
		"<style>.hide { display: none }</style></head><body>"
		"<div id='main' class='page'>"
		"  <div class='box'><ul class='list'>"
		"    <li class='item' data-src='a.jpg'><a href='/m/1'><b>One</b> &amp; more</a></li>"
		"    <li class='item'><a href='/m/2'>Two</a><img src='blank.gif' data-src='b.jpg'></li>"
		"    <li class='item hide'><a href='/m/3'>Three &lt;4&gt;</a></li>"
		"  </ul></div>"
		"  <script>var x = 1 < 2;</script>"
		"</div></body></html>"), true);

	// by tag, class, id, attribute; script and style are nodes like any other
	CHECK_EQ(doc.select("li").size(), size_t(3));
	CHECK_EQ(doc.select(".item").size(), size_t(3));
	CHECK_EQ(doc.select("li.hide").size(), size_t(1));
	CHECK_EQ(doc.select("#main").size(), size_t(1));
	CHECK_EQ(doc.select("[data-src]").size(), size_t(2));
	CHECK_EQ(doc.select("script").size(), size_t(1));
	CHECK_EQ(doc.select("style").size(), size_t(1));

	// descendant and child combinators: the li's are inside the div but are no div's children
	CHECK_EQ(doc.select("div li").size(), size_t(3));
	CHECK_EQ(doc.select("ul > li").size(), size_t(3));
	CHECK_EQ(doc.select("div > li").size(), size_t(0));
	CHECK_EQ(doc.select("li b").size(), size_t(1));
	// :nth-child; and a comma list finds each node once even when #main matches two of its parts
	CHECK_EQ(doc.select("li:nth-child(2)").size(), size_t(1));
	CHECK_EQ(doc.select("img, title").size(), size_t(2));
	CHECK_EQ(doc.select("#main, .list, #main").size(), size_t(2));

	// text(): the descendants' text joined, entities read, whitespace collapsed and trimmed
	CHECK_EQ(doc.selectFirst("li.item").text(), std::string("One & more"));
	CHECK_EQ(doc.selectFirst("b").text(), std::string("One"));
	CHECK_EQ(doc.selectFirst("li.hide").text(), std::string("Three <4>"));
	CHECK_EQ(doc.selectFirst("title").text(), std::string("Manga & More"));

	// attr(): present and absent, the name matched as HTML matches it; tag() names the element
	CHECK_EQ(doc.selectFirst("li.item").attr("data-src"), std::string("a.jpg"));
	CHECK_EQ(doc.selectFirst("a").attr("href"), std::string("/m/1"));
	CHECK_EQ(doc.selectFirst("a").attr("title"), std::string(""));
	CHECK_EQ(doc.selectFirst("img").attr("SRC"), std::string("blank.gif"));
	CHECK_EQ(doc.selectFirst("img").tag(), std::string("img"));

	// html(): outerHTML back as written (lexbor's serializer uses double quotes and keeps the escape)
	CHECK_EQ(doc.selectFirst("a").html(), std::string("<a href=\"/m/1\"><b>One</b> &amp; more</a>"));
	// a void element: attributes in their written order, no closing tag
	CHECK_EQ(doc.selectFirst("img").html(), std::string("<img src=\"blank.gif\" data-src=\"b.jpg\">"));

	// a node's select searches only inside it, never returning the node itself
	HtmlNode main = doc.selectFirst("#main");
	CHECK_EQ(main.valid(), true);
	CHECK_EQ(main.select("li").size(), size_t(3));
	CHECK_EQ(main.select("#main").size(), size_t(0));
	HtmlNode li1 = doc.selectFirst("li.item");
	CHECK_EQ(li1.select("a").size(), size_t(1));
	CHECK_EQ(li1.select("img").size(), size_t(0));	// the img lives in the next li
	CHECK_EQ(li1.selectFirst("b").text(), std::string("One"));

	// a broken selector, and an empty selector, are nothing found, not a crash
	CHECK_EQ(doc.select("div[[").size(), size_t(0));
	CHECK_EQ(doc.select("##").size(), size_t(0));
	CHECK_EQ(doc.select("").size(), size_t(0));
	CHECK_EQ(doc.selectFirst("###").valid(), false);

	// empty input parses and holds nothing; a default handle answers instead of throwing
	HtmlDoc empty;
	CHECK_EQ(empty.parse(""), true);
	CHECK_EQ(empty.select("div").size(), size_t(0));
	CHECK_EQ(empty.selectFirst("div").valid(), false);
	HtmlNode none;
	CHECK_EQ(none.valid(), false);
	CHECK_EQ(none.text(), std::string(""));
	CHECK_EQ(none.attr("href"), std::string(""));
	CHECK_EQ(none.html(), std::string(""));
	CHECK_EQ(none.select("div").size(), size_t(0));

	// malformed HTML parses as browsers do: p closes before li, crossed tags are fixed up
	HtmlDoc bad;
	CHECK_EQ(bad.parse("<div class='x'><p>text<li>item</div>"), true);
	CHECK_EQ(bad.select("p").size(), size_t(1));
	CHECK_EQ(bad.select("li").size(), size_t(1));
	CHECK_EQ(bad.selectFirst("div.x > li").text(), std::string("item"));
	CHECK_EQ(bad.parse("<div><span></div><span>"), true);	// the re-parse also drops the old tree, cleanly
	CHECK_EQ(bad.select("div span").size(), size_t(1));

	// the caps: over 8 MB in is refused whole (the document stays usable), one select returns at most 20000
	HtmlDoc cap;
	CHECK_EQ(cap.parse(std::string(8u * 1024u * 1024u + 1, 'x')), false);
	std::string many;
	for (int i = 0; i < 20005; i++) many += "<div></div>";
	CHECK_EQ(cap.parse(many), true);
	CHECK_EQ(cap.select("div").size(), size_t(20000));
	CHECK_EQ(cap.selectFirst("div").valid(), true);
}

// the page cache: a page goes in and comes back, the least recently used goes first over the cap, and the index
// survives a restart
static void testPageCache()
{
	char tmpl[] = "/tmp/bp-pagecache-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made;
	std::string dir = root + "/state/manga/cache";
	const uint8_t five[5] = {1, 2, 3, 4, 5};
	std::vector<uint8_t> ten(10, 0x5A);

	{
		// the cache folder is made when it isn't there
		PageCache c;
		CHECK_EQ(c.open(dir, 1000), true);
		CHECK_EQ(c.count(), size_t(0));
		CHECK_EQ(c.size(), (uint64_t)0);

		// a page goes in and comes back
		CHECK_EQ(c.put("https://example.com/one.jpg", five, sizeof five), true);
		std::vector<uint8_t> out;
		CHECK_EQ(c.get("https://example.com/one.jpg", out), true);
		std::vector<uint8_t> want(five, five + sizeof five);
		CHECK_EQ(out == want, true);
		CHECK_EQ(c.count(), size_t(1));
		CHECK_EQ(c.size(), (uint64_t)sizeof five);
		CHECK_EQ(c.has("https://example.com/one.jpg"), true);
		CHECK_EQ(c.has("https://example.com/two.jpg"), false);
		CHECK_EQ(c.get("https://example.com/two.jpg", out), false);

		// the path is the same every time and stays inside the folder: the name is the key's hash
		std::string p = c.pathFor("https://example.com/one.jpg");
		CHECK_EQ(p, c.pathFor("https://example.com/one.jpg"));
		CHECK_EQ(p.find(dir + "/") == 0, true);
		CHECK_EQ(p.find("..") == std::string::npos, true);
		CHECK_EQ(p.substr(dir.size() + 1, 2).size(), size_t(2));	// the fan-out folder
		CHECK_EQ(p[dir.size() + 3], '/');
		CHECK_EQ(p.substr(p.find_last_of('/') + 1).size(), size_t(20));	// 16 hex characters and ".bin"
		CHECK_EQ(access(p.c_str(), F_OK), 0);

		// the index holds no key: a page's URL can carry a credential (Kavita's API key), so only its digest is kept
		const uint8_t one[] = {1};
		CHECK_EQ(c.put("https://kavita.example/api/opds/SECRETKEY123/page/1", one, sizeof one), true);
		CHECK_EQ(c.save(), true);
		std::vector<uint8_t> idx;
		FILE* f = fopen((dir + "/index.tsv").c_str(), "rb");
		CHECK_EQ(f != nullptr, true);
		if (f)
		{
			char buf[4096];
			size_t n;
			while ((n = fread(buf, 1, sizeof buf, f)) > 0) idx.insert(idx.end(), buf, buf + n);
			fclose(f);
		}
		std::string idxText(idx.begin(), idx.end());
		CHECK_EQ(idxText.find("SECRETKEY123"), std::string::npos);
		CHECK_EQ(idxText.find("example.com"), std::string::npos);
		CHECK_EQ(c.has("https://kavita.example/api/opds/SECRETKEY123/page/1"), true);
	}

	{
		// the least recently used page goes first, and a page that is asked for is safe for a while
		PageCache c;
		CHECK_EQ(c.open(root + "/lru", 30), true);
		CHECK_EQ(c.put("a", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("b", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("c", ten.data(), ten.size()), true);
		std::vector<uint8_t> out;
		CHECK_EQ(c.get("a", out), true);	// a is used now
		CHECK_EQ(c.has("b"), true);		// b is used now too: c is the oldest
		CHECK_EQ(c.put("d", ten.data(), ten.size()), true);
		CHECK_EQ(c.count(), size_t(3));
		CHECK_EQ(c.size(), (uint64_t)30);
		CHECK_EQ(c.has("c"), false);
		CHECK_EQ(c.has("a"), true);
		CHECK_EQ(c.has("b"), true);
		CHECK_EQ(c.has("d"), true);
	}

	{
		// the cap holds over many pages
		PageCache c;
		CHECK_EQ(c.open(root + "/many", 1000), true);
		std::vector<uint8_t> page(100, 0x33);
		for (int i = 0; i < 50; i++)
		{
			std::string key = "page-" + std::to_string(i);
			CHECK_EQ(c.put(key, page.data(), page.size()), true);
		}
		CHECK_EQ(c.size(), (uint64_t)1000);
		CHECK_EQ(c.count(), size_t(10));
		CHECK_EQ(c.has("page-0"), false);	// the oldest went
		CHECK_EQ(c.has("page-49"), true);

		// a smaller cap gives the oldest pages up at once
		c.setLimit(300);
		CHECK_EQ(c.size(), (uint64_t)300);
		CHECK_EQ(c.count(), size_t(3));

		// a page bigger than the whole cap is refused: it would never fit
		std::vector<uint8_t> big(400, 0x44);
		CHECK_EQ(c.put("big", big.data(), big.size()), false);
		CHECK_EQ(c.has("big"), false);
		CHECK_EQ(c.size(), (uint64_t)300);
		CHECK_EQ(c.count(), size_t(3));

		// the cache empties
		c.clear();
		CHECK_EQ(c.count(), size_t(0));
		CHECK_EQ(c.size(), (uint64_t)0);
		CHECK_EQ(c.has("page-49"), false);
		CHECK_EQ(access(c.pathFor("page-49").c_str(), F_OK), -1);
	}

	{
		// another cache keeps its pages
		PageCache c;
		CHECK_EQ(c.open(root + "/keep", 1000), true);
		CHECK_EQ(c.put("one", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("two", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("three", ten.data(), ten.size()), true);
	}
	{
		PageCache c;
		CHECK_EQ(c.open(root + "/keep", 1000), true);
		CHECK_EQ(c.count(), size_t(3));
		CHECK_EQ(c.size(), (uint64_t)30);
		CHECK_EQ(access(c.pathFor("one").c_str(), F_OK), 0);
		CHECK_EQ(access(c.pathFor("three").c_str(), F_OK), 0);
	}
	{
		// the index is where it should be, with a line per page
		std::ifstream in((root + "/keep/index.tsv").c_str());
		std::string line;
		int lines = 0;
		while (std::getline(in, line))
			if (!line.empty() && line[0] != '#') lines++;
		CHECK_EQ(lines, 3);
	}

	{
		// the order the pages were used in comes back with the index
		PageCache c;
		CHECK_EQ(c.open(root + "/order", 1000), true);
		CHECK_EQ(c.put("one", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("two", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("three", ten.data(), ten.size()), true);
		std::vector<uint8_t> out;
		CHECK_EQ(c.get("two", out), true);	// two is used now: one is the oldest
		CHECK_EQ(c.save(), true);
	}
	{
		PageCache c;
		CHECK_EQ(c.open(root + "/order", 20), true);
		CHECK_EQ(c.count(), size_t(2));
		CHECK_EQ(c.has("one"), false);	// the oldest page went first again
		CHECK_EQ(c.has("two"), true);
		CHECK_EQ(c.has("three"), true);
	}

	{
		// a page whose file is gone is dropped when the cache opens again
		PageCache c;
		CHECK_EQ(c.open(root + "/gone", 1000), true);
		CHECK_EQ(c.put("a", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("b", ten.data(), ten.size()), true);
		CHECK_EQ(c.save(), true);
		unlink(c.pathFor("a").c_str());
	}
	{
		PageCache c;
		CHECK_EQ(c.open(root + "/gone", 1000), true);
		CHECK_EQ(c.count(), size_t(1));
		CHECK_EQ(c.size(), (uint64_t)10);
		CHECK_EQ(c.has("a"), false);
		CHECK_EQ(c.has("b"), true);
	}

	{
		// a damaged index is rebuilt from the files
		PageCache c;
		CHECK_EQ(c.open(root + "/corrupt", 1000), true);
		CHECK_EQ(c.put("x", ten.data(), ten.size()), true);
		CHECK_EQ(c.put("y", five, sizeof five), true);
		CHECK_EQ(c.save(), true);
	}
	{
		FILE* f = fopen((root + "/corrupt/index.tsv").c_str(), "wb");
		if (f)
		{
			fputs("this is not an index\n", f);
			fclose(f);
		}
		PageCache c;
		CHECK_EQ(c.open(root + "/corrupt", 1000), true);
		CHECK_EQ(c.count(), size_t(2));	// the pages are counted all the same
		CHECK_EQ(c.size(), (uint64_t)(ten.size() + sizeof five));
		CHECK_EQ(c.has("x"), true);		// the name is the key's hash: the page is found anyway
		std::vector<uint8_t> out;
		CHECK_EQ(c.get("y", out), true);
		CHECK_EQ(out.size(), sizeof five);
	}

	std::string cmd = "rm -rf '" + root + "'";
	if (system(cmd.c_str()) != 0) fprintf(stderr, "could not remove %s\n", root.c_str());
}

// the cover cache: the same PageCache the reader's pages use, opened at <state>/manga/cache/covers with a 50 MB cap.
// the pure parts are PageCache's own (key from URL via fnv1a, LRU eviction); this test names the cover-cache-specific
// contract: a URL is the key, two different URLs land in different files, and a cap that fits only a few covers
// gives the oldest up
static void testCoverCache()
{
	char tmpl[] = "/tmp/bp-covercache-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made;
	std::string dir = root + "/covers";
	// two covers the reader might fetch: one small, one larger
	std::vector<uint8_t> small(1024, 0xAA);
	std::vector<uint8_t> large(100 * 1024, 0xBB);
	const uint64_t cap = 250 * 1024;	// 250 KB: fits two large, not three

	{
		PageCache c;
		CHECK_EQ(c.open(dir, cap), true);

		// a URL as key: the same URL gives the same path every time (fnv1a over the bytes)
		std::string url1 = "https://cdn.example.org/covers/series-42.jpg?v=3";
		std::string url2 = "https://cdn.example.org/covers/series-99.png";
		CHECK_EQ(c.pathFor(url1), c.pathFor(url1));
		CHECK_EQ(c.pathFor(url1) != c.pathFor(url2), true);
		CHECK_EQ(c.pathFor(url1).find(dir + "/") == 0, true);
		CHECK_EQ(c.pathFor(url1).find("..") == std::string::npos, true);

		// roundtrip: bytes in, bytes back, exactly
		CHECK_EQ(c.put(url1, small.data(), small.size()), true);
		std::vector<uint8_t> out;
		CHECK_EQ(c.get(url1, out), true);
		CHECK_EQ(out == small, true);
		CHECK_EQ(c.has(url1), true);
		CHECK_EQ(c.has(url2), false);
		CHECK_EQ(c.count(), size_t(1));
		CHECK_EQ(c.size(), (uint64_t)small.size());

		// the cap holds: three large covers over a 250 KB cap gives the oldest up
		CHECK_EQ(c.put("https://a/1", large.data(), large.size()), true);
		CHECK_EQ(c.put("https://a/2", large.data(), large.size()), true);
		CHECK_EQ(c.count(), size_t(3));		// the small one, then the two large
		CHECK_EQ(c.put("https://a/3", large.data(), large.size()), true);
		CHECK_EQ(c.size() <= cap, true);
		CHECK_EQ(c.has(url1), false);	// the small one from before is the oldest: gone
		CHECK_EQ(c.has("https://a/1"), false);	// the first large is the next oldest: gone too
		CHECK_EQ(c.has("https://a/2"), true);
		CHECK_EQ(c.has("https://a/3"), true);

		// a cover bigger than the whole cap is refused (it would empty the cache for itself)
		std::vector<uint8_t> huge(cap + 1, 0xCC);
		CHECK_EQ(c.put("https://huge/x", huge.data(), huge.size()), false);
		CHECK_EQ(c.has("https://huge/x"), false);

		// the order survives a restart through save/open (the index on disk)
		CHECK_EQ(c.get("https://a/2", out), true);	// 2 is used now: 3 is the oldest
		CHECK_EQ(c.save(), true);
	}
	{
		// reopen with a smaller cap: only one large cover fits, so the oldest (3) is evicted
		PageCache c;
		CHECK_EQ(c.open(dir, 150 * 1024), true);
		CHECK_EQ(c.count(), size_t(1));
		CHECK_EQ(c.has("https://a/3"), false);	// the oldest went at the smaller cap
		CHECK_EQ(c.has("https://a/2"), true);	// the one just used survives
	}

	std::string cmd = "rm -rf '" + root + "'";
	if (system(cmd.c_str()) != 0) fprintf(stderr, "could not remove %s\n", root.c_str());
}

// the downloads queue: the order, pause per item and for all, the card's low space, and the TSV that lets a quit resume
// at the next page not written
static void testDlQueue()
{
	char tmpl[] = "/tmp/bp-dlq-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made;
	std::string state = root + "/state";

	auto mk = [](const std::string& series, const std::string& chapter, int pages) {
		DlItem it;
		it.seriesId = series;
		it.chapterId = chapter;
		it.id = series + "\n" + chapter;	// the key the queue and the page use
		it.seriesTitle = "Series " + series;
		it.chapterTitle = "Chapter " + chapter;
		it.source = "komga/shelf";
		it.added = 1000;
		it.target = "/data/Manga/" + series + "/" + chapter + ".cbz";
		for (int i = 0; i < pages; i++)
			it.pageUrls.push_back("https://example.org/" + series + "/" + chapter + "/" + std::to_string(i + 1) + ".jpg");
		return it;
	};

	DownloadQueue q;
	CHECK_EQ(q.load(state), true);	// no file yet: an empty queue
	CHECK_EQ(q.items().size(), size_t(0));
	CHECK_EQ(q.next() == nullptr, true);
	CHECK_EQ(q.pendingPages(), 0);
	CHECK_EQ(DownloadQueue().load(""), false);	// nowhere to read from
	uint64_t serial = q.serial();

	DlItem a = mk("s1", "c1", 3), b = mk("s1", "c2", 2), c = mk("s2", "c1", 4);
	q.add(a);
	CHECK_EQ(q.serial() > serial, true);	// every change grows the serial
	serial = q.serial();
	q.add(b);
	q.add(c);
	CHECK_EQ(q.items().size(), size_t(3));
	CHECK_EQ(q.serial() > serial, true);

	// the key the two ids make when the caller leaves it out
	DlItem noid = mk("s3", "c9", 1);
	noid.id.clear();
	q.add(noid);
	CHECK_EQ(q.items().size(), size_t(4));
	CHECK_EQ(q.items()[3].id, std::string("s3\nc9"));
	q.remove("s3\nc9");
	CHECK_EQ(q.items().size(), size_t(3));

	// a duplicate id is one item, whatever else it carries
	DlItem dup = a;
	dup.chapterTitle = "Chapter 1 (again)";
	serial = q.serial();
	q.add(dup);
	CHECK_EQ(q.items().size(), size_t(3));
	CHECK_EQ(q.items()[0].chapterTitle, a.chapterTitle);
	CHECK_EQ(q.serial(), serial);	// nothing changed, so nothing redraws

	// the first waiting one, in the order they were added
	CHECK_EQ(q.next() != nullptr, true);
	if (q.next()) CHECK_EQ(q.next()->id, a.id);

	// pausing one takes it out of the running without touching the others
	q.pause(b.id);
	CHECK_EQ(q.items()[1].state, DlItem::Paused);
	CHECK_EQ(q.next() && q.next()->id == a.id, true);

	q.started(a.id);
	CHECK_EQ(q.items()[0].state, DlItem::Running);
	CHECK_EQ(q.next() && q.next()->id == c.id, true);	// A running, B paused

	// all paused: nothing starts; resuming all gives the queue back, and B stays paused on its own
	q.pauseAll();
	CHECK_EQ(q.allPaused(), true);
	CHECK_EQ(q.next() == nullptr, true);
	q.resumeAll();
	CHECK_EQ(q.allPaused(), false);
	CHECK_EQ(q.next() && q.next()->id == c.id, true);
	CHECK_EQ(q.items()[1].state, DlItem::Paused);
	// resuming one chapter while all are paused means downloads running again
	q.pauseAll();
	q.resume(b.id);
	CHECK_EQ(q.allPaused(), false);
	CHECK_EQ(q.next() && q.next()->id == b.id, true);

	// the card under 500 MB: nothing starts, the one running keeps going
	serial = q.serial();
	q.setLowSpace(true);
	CHECK_EQ(q.next() == nullptr, true);
	CHECK_EQ(q.serial() > serial, true);
	q.pageDone(a.id, 100);
	CHECK_EQ(q.items()[0].done, 1);
	CHECK_EQ(q.items()[0].bytes, (uint64_t)100);
	CHECK_EQ(q.pendingPages(), 2 + 2 + 4);	// A's other two, B's two, C's four
	q.setLowSpace(false);
	CHECK_EQ(q.next() != nullptr, true);

	// pages counted in order; a failure keeps them, and a retry resumes at the next one
	q.pageDone(a.id, 50);
	CHECK_EQ(q.items()[0].done, 2);
	CHECK_EQ(q.items()[0].bytes, (uint64_t)150);
	q.pageDone(b.id, 10);
	q.failed(b.id, "network gone");
	CHECK_EQ(q.items()[1].state, DlItem::Failed);
	CHECK_EQ(q.items()[1].done, 1);
	CHECK_EQ(q.items()[1].error, std::string("network gone"));
	CHECK_EQ(q.next() && q.next()->id == c.id, true);	// a failed one doesn't run by itself
	q.retry(b.id);
	CHECK_EQ(q.items()[1].state, DlItem::Waiting);
	CHECK_EQ(q.items()[1].done, 1);	// where it stopped
	CHECK_EQ(q.items()[1].error, std::string(""));
	CHECK_EQ(q.next() && q.next()->id == b.id, true);
	CHECK_EQ(q.pendingPages(), 1 + 1 + 4);

	// finished: out of the queue's work, still in memory for the page until clearDone()
	q.finished(a.id);
	CHECK_EQ(q.items()[0].state, DlItem::Done);
	CHECK_EQ(q.items().size(), size_t(3));
	CHECK_EQ(q.pendingPages(), 1 + 4);
	CHECK_EQ(q.next() && q.next()->id == b.id, true);

	// a chapter under way when the player quits comes back waiting
	q.started(c.id);
	CHECK_EQ(q.items()[2].state, DlItem::Running);
	CHECK_EQ(q.save(), true);

	// the file: the header, the two unfinished chapters, and no Done one
	{
		std::ifstream f(state + "/manga/downloads-queue.tsv");
		std::string line;
		std::getline(f, line);
		CHECK_EQ(line, std::string("# banana-player manga downloads-queue v1"));
		std::string rest, l;
		while (std::getline(f, l)) rest += l + "\n";
		CHECK_EQ(rest.find(a.target) == std::string::npos, true);
		CHECK_EQ(rest.find(b.target) != std::string::npos, true);
	}

	// saved and read back: every field, in the queue's order, Running as Waiting
	DownloadQueue q2;
	CHECK_EQ(q2.load(state), true);
	std::vector<DlItem> its = q2.items();
	CHECK_EQ(its.size(), size_t(2));
	if (its.size() == 2)
	{
		CHECK_EQ(its[0].id, b.id);
		CHECK_EQ(its[0].seriesId, b.seriesId);
		CHECK_EQ(its[0].seriesTitle, b.seriesTitle);
		CHECK_EQ(its[0].chapterId, b.chapterId);
		CHECK_EQ(its[0].chapterTitle, b.chapterTitle);
		CHECK_EQ(its[0].source, b.source);
		CHECK_EQ(its[0].pageUrls, b.pageUrls);
		CHECK_EQ(its[0].done, 1);
		CHECK_EQ(its[0].bytes, (uint64_t)10);
		CHECK_EQ(its[0].added, b.added);
		CHECK_EQ(its[0].state, DlItem::Waiting);
		CHECK_EQ(its[0].target, b.target);
		CHECK_EQ(its[1].id, c.id);
		CHECK_EQ(its[1].state, DlItem::Waiting);	// was Running: a quit mid-chapter resumes
		CHECK_EQ(its[1].done, 0);
		CHECK_EQ(its[1].pageUrls, c.pageUrls);
	}
	CHECK_EQ(q2.next() && q2.next()->id == b.id, true);

	// every field through the file, with tabs and newlines in titles, errors and URLs
	DownloadQueue q3;
	CHECK_EQ(q3.load(root + "/odd"), true);
	DlItem odd;
	odd.seriesId = "odd\t1";
	odd.chapterId = "ch\n2";
	odd.id = odd.seriesId + "\n" + odd.chapterId;
	odd.seriesTitle = "Tab\there\nNew line\\Back";
	odd.chapterTitle = "Ch\t2\naway";
	odd.source = "src\twith\ttabs";
	odd.pageUrls = {"https://example.org/a\tb.jpg", "https://example.org/c\nd.jpg", "https://example.org/e\\f.jpg"};
	odd.done = 1;
	odd.state = DlItem::Failed;
	odd.error = "gone\taway\nand back";
	odd.added = 1234567890123LL;
	odd.bytes = 9876543210ULL;
	odd.target = "/data/Manga/odd\ttarget\n.cbz";
	q3.add(odd);
	q3.failed(odd.id, odd.error);	// add() starts clean; the error comes from the worker's report
	CHECK_EQ(q3.save(), true);
	DownloadQueue q4;
	CHECK_EQ(q4.load(root + "/odd"), true);
	std::vector<DlItem> oddBack = q4.items();
	CHECK_EQ(oddBack.size(), size_t(1));
	if (oddBack.size() == 1)
	{
		const DlItem& r = oddBack[0];
		CHECK_EQ(r.id, odd.id);
		CHECK_EQ(r.seriesId, odd.seriesId);
		CHECK_EQ(r.seriesTitle, odd.seriesTitle);
		CHECK_EQ(r.chapterId, odd.chapterId);
		CHECK_EQ(r.chapterTitle, odd.chapterTitle);
		CHECK_EQ(r.source, odd.source);
		CHECK_EQ(r.pageUrls, odd.pageUrls);	// each one back as it went in, the tab and the newline too
		CHECK_EQ(r.done, 1);
		CHECK_EQ(r.state, DlItem::Failed);
		CHECK_EQ(r.error, odd.error);
		CHECK_EQ(r.added, odd.added);
		CHECK_EQ(r.bytes, odd.bytes);
		CHECK_EQ(r.target, odd.target);
	}
	// a retry after the load resumes at the page it stopped on
	q4.retry(odd.id);
	CHECK_EQ(q4.items()[0].state, DlItem::Waiting);
	CHECK_EQ(q4.items()[0].done, 1);

	// a broken line in the file is skipped; the rest of the queue loads
	{
		mkdir((root + "/bad").c_str(), 0755);
		mkdir((root + "/bad/manga").c_str(), 0755);
		std::ofstream f(root + "/bad/manga/downloads-queue.tsv");
		f << "# banana-player manga downloads-queue v1\n";
		f << "g1\ts\tGood\ts\tOne\tsrc\twaiting\t0\t0\t100\t\tt1\thttps://x/1.jpg\n";
		f << "this line has no tabs at all\n";
		f << "g2\ts\tGood\ts\tTwo\tsrc\trunning\t1\t5\t200\t\t\thttps://x/2.jpg\n";
		f << "g3\ts\tGood\ts\tThree\tsrc\tsleeping\t0\t0\t300\t\t\thttps://x/3.jpg\n";	// no such state
		f << "g4\ts\tGood\ts\tFour\tsrc\twaiting\t9\t0\t400\t\t\thttps://x/4.jpg\n";	// done past its pages
		f << "g5\ts\tGood\ts\tFive\tsrc\twaiting\t0\tx\t500\t\t\thttps://x/5.jpg\n";	// bytes that aren't a number
		f << "g6\ts\tGood\ts\tSix\n";	// too few columns
	}
	DownloadQueue qb;
	CHECK_EQ(qb.load(root + "/bad"), true);
	CHECK_EQ(qb.items().size(), size_t(2));
	if (qb.items().size() == 2)
	{
		CHECK_EQ(qb.items()[0].id, std::string("g1"));
		CHECK_EQ(qb.items()[1].id, std::string("g2"));
		CHECK_EQ(qb.items()[1].state, DlItem::Waiting);	// running in the file
		CHECK_EQ(qb.items()[1].done, 1);
		CHECK_EQ(qb.items()[1].pageUrls.size(), size_t(1));
	}

	// Done items leave memory only when the page says so
	serial = q.serial();
	q.clearDone();
	CHECK_EQ(q.items().size(), size_t(2));
	CHECK_EQ(q.serial() > serial, true);
	CHECK_EQ(q.items()[0].id, b.id);

	unlink((state + "/manga/downloads-queue.tsv").c_str());
	rmdir((state + "/manga").c_str());
	rmdir(state.c_str());
	unlink((root + "/odd/manga/downloads-queue.tsv").c_str());
	rmdir((root + "/odd/manga").c_str());
	rmdir((root + "/odd").c_str());
	unlink((root + "/bad/manga/downloads-queue.tsv").c_str());
	rmdir((root + "/bad/manga").c_str());
	rmdir((root + "/bad").c_str());
	rmdir(root.c_str());
}

// removing queue items: a failed or a waiting chapter can leave, and Clear failed takes the failed ones only
static void testMangaDlRemove()
{
	auto mk = [](const std::string& id) {
		DlItem it;
		it.id = id;
		it.seriesId = "s";
		it.chapterId = id;
		it.chapterTitle = "Chapter " + id;
		it.pageUrls = {"https://example.org/" + id + "/1.jpg"};
		return it;
	};

	DownloadQueue q;
	CHECK_EQ(q.load(""), false);	// no state folder: the queue still works in memory
	q.add(mk("a"));
	q.add(mk("b"));
	q.add(mk("c"));
	q.failed("b", "network gone");
	CHECK_EQ(q.items().size(), size_t(3));

	// the failed one goes; the others keep their order
	uint64_t serial = q.serial();
	q.remove("b");
	CHECK_EQ(q.items().size(), size_t(2));
	CHECK_EQ(q.serial() > serial, true);
	CHECK_EQ(q.items()[0].id, std::string("a"));
	CHECK_EQ(q.items()[1].id, std::string("c"));

	// a queued (waiting) one goes the same way
	serial = q.serial();
	q.remove("a");
	CHECK_EQ(q.items().size(), size_t(1));
	CHECK_EQ(q.items()[0].id, std::string("c"));
	CHECK_EQ(q.serial() > serial, true);

	// an id that isn't there is no change, so nothing redraws
	serial = q.serial();
	q.remove("nope");
	CHECK_EQ(q.items().size(), size_t(1));
	CHECK_EQ(q.serial(), serial);

	// Clear failed takes the failed ones only: the running, waiting and done ones stay
	DownloadQueue q2;
	q2.load("");
	q2.add(mk("run"));
	q2.add(mk("wait"));
	q2.add(mk("bad1"));
	q2.add(mk("done"));
	q2.add(mk("bad2"));
	q2.started("run");
	q2.failed("bad1", "gone");
	q2.finished("done");
	q2.failed("bad2", "gone again");
	CHECK_EQ(q2.items().size(), size_t(5));
	serial = q2.serial();
	q2.clearFailed();
	CHECK_EQ(q2.items().size(), size_t(3));
	CHECK_EQ(q2.serial() > serial, true);
	CHECK_EQ(q2.items()[0].id, std::string("run"));
	CHECK_EQ(q2.items()[0].state, DlItem::Running);
	CHECK_EQ(q2.items()[1].id, std::string("wait"));
	CHECK_EQ(q2.items()[1].state, DlItem::Waiting);
	CHECK_EQ(q2.items()[2].id, std::string("done"));
	CHECK_EQ(q2.items()[2].state, DlItem::Done);
	// with none failed it changes nothing
	serial = q2.serial();
	q2.clearFailed();
	CHECK_EQ(q2.items().size(), size_t(3));
	CHECK_EQ(q2.serial(), serial);
}

// the repository index (design 5.3): reading it, validating its sources, checksums, versions, resolving file URLs
static void testMangaRepo()
{
	static const std::string SHA = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";	// "abc"

	// a valid index in the design's exact format: relative file and icon, api as a number, nsfw as a bool; an
	// escaped quote in a name reads back whole; one source with an impossible id and one with a broken version
	// are skipped and named, the rest kept
	std::string good = R"JSON({
		"format": 1,
		"name": "Test repository",
		"homepage": "https://repos.example.org",
		"sources": [
			{ "id": "ember-reader", "name": "Ember Reader", "lang": "en", "version": "1.2.0", "api": 1, "nsfw": false,
			  "file": "sources/ember-reader.lua", "sha256": "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
			  "size": 18342, "icon": "icons/ember-reader.png", "description": "One line." },
			{ "id": "tide.scanner", "name": "Tide \"Scanner\"", "lang": "pt-br", "version": "0.9", "api": "1", "nsfw": true,
			  "file": "sources/tide.lua", "sha256": "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD" },
			{ "id": "sky-manga", "name": "Sky Manga", "lang": "all", "version": "2",
			  "file": "https://cdn.example.net/sources/sky.lua", "sha256": "0000000000000000000000000000000000000000000000000000000000000000" },
			{ "id": "BAD_ID!", "name": "Broken", "lang": "en", "version": "1.0", "file": "sources/broken.lua", "sha256": "9f2c" },
			{ "id": "late", "name": "Late", "lang": "en", "version": "1.2.x", "file": "sources/late.lua", "sha256": "9f2c" }
		]
	})JSON";
	RepoIndex idx;
	std::string err;
	CHECK_EQ(parseRepoIndex(good, idx, err), true);
	CHECK_EQ(idx.name, std::string("Test repository"));
	CHECK_EQ(idx.homepage, std::string("https://repos.example.org"));
	CHECK_EQ(idx.formatVersion, 1);
	CHECK_EQ(idx.sources.size(), (size_t)3);	// the two broken ones skipped
	CHECK_EQ(err.find("skipped source 4 (BAD_ID!)") != std::string::npos, true);
	CHECK_EQ(err.find("skipped source 5 (late)") != std::string::npos, true);
	CHECK_EQ(idx.sources[0].id, std::string("ember-reader"));
	CHECK_EQ(idx.sources[0].url, std::string("sources/ember-reader.lua"));	// as the index writes it, relative
	CHECK_EQ(idx.sources[0].icon, std::string("icons/ember-reader.png"));
	CHECK_EQ(idx.sources[0].minApp, std::string("1"));	// the api number kept as text
	CHECK_EQ(idx.sources[0].adult, false);
	CHECK_EQ(idx.sources[0].sha256, SHA);
	CHECK_EQ(idx.sources[1].name, std::string("Tide \"Scanner\""));
	CHECK_EQ(idx.sources[1].adult, true);
	CHECK_EQ(idx.sources[1].lang, std::string("pt-br"));
	CHECK_EQ(idx.sources[2].url, std::string("https://cdn.example.net/sources/sky.lua"));
	CHECK_EQ(idx.sources[2].minApp, std::string(""));	// no api in the index
	CHECK_EQ(idx.sources[2].icon, std::string(""));

	// an index with a format this build doesn't read is refused whole (design 5.2's rule for a newer script api)
	CHECK_EQ(parseRepoIndex("{\"format\": 2, \"name\": \"x\", \"sources\": []}", idx, err), false);
	CHECK_EQ(err.find("format") != std::string::npos, true);
	// format missing reads as 1
	CHECK_EQ(parseRepoIndex("{\"name\": \"x\", \"sources\": []}", idx, err), true);
	CHECK_EQ(idx.formatVersion, 1);

	// malformed JSON false, in every way it can be malformed
	for (const char* bad : {"", "{", "{\"format\": 1, \"sources\": [", "not json", "{} {}", "true", "[1,2]",
						 "{\"format\": 1}", "{\"format\": \"x\", \"sources\": []}"})
		CHECK_EQ(parseRepoIndex(bad, idx, err), false);

	// the caps: 1 MB of input (design 5.3), 2000 sources
	CHECK_EQ(parseRepoIndex(std::string(1024 * 1024 + 1, 'x'), idx, err), false);
	std::string many = "{\"format\": 1, \"sources\": [";
	for (int k = 0; k < 2001; k++)
	{
		if (k) many += ",";
		many += "{\"id\":\"s" + std::to_string(k) + "\",\"name\":\"S\",\"lang\":\"en\",\"version\":\"1\",\"file\":\"s.lua\",\"sha256\":\"" + SHA + "\"}";
	}
	CHECK_EQ(parseRepoIndex(many + "]}", idx, err), false);
	CHECK_EQ(err.find("2000") != std::string::npos, true);
	// exactly 2000 fits
	std::string just2000 = "{\"format\": 1, \"sources\": [";
	for (int k = 0; k < 2000; k++)
	{
		if (k) just2000 += ",";
		just2000 += "{\"id\":\"s" + std::to_string(k) + "\",\"name\":\"S\",\"lang\":\"en\",\"version\":\"1\",\"file\":\"s.lua\",\"sha256\":\"" + SHA + "\"}";
	}
	CHECK_EQ(parseRepoIndex(just2000 + "]}", idx, err), true);
	CHECK_EQ(idx.sources.size(), (size_t)2000);

	// the design's repositories are HTTPS (5.3): an absolute http file is skipped; and an icon with a space in it
	CHECK_EQ(parseRepoIndex("{\"format\":1,\"sources\":[{\"id\":\"a\",\"name\":\"A\",\"lang\":\"en\",\"version\":\"1\",\"file\":\"http://cdn.example/a.lua\",\"sha256\":\"" + SHA + "\"}]}", idx, err), true);
	CHECK_EQ(idx.sources.size(), (size_t)0);
	CHECK_EQ(err.find("not https") != std::string::npos, true);

	// SHA-256 over bytes: the FIPS test vector for "abc" and for the empty string
	CHECK_EQ(sha256Hex((const uint8_t*)"abc", 3), SHA);
	CHECK_EQ(sha256Hex((const uint8_t*)"", 0), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(sha256Hex(nullptr, 0), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(sha256Hex(nullptr, 5), std::string(""));	// bytes claimed but none given
	// the index's digest, upper or lower case
	CHECK_EQ(sha256Matches(SHA, (const uint8_t*)"abc", 3), true);
	CHECK_EQ(sha256Matches("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD", (const uint8_t*)"abc", 3), true);
	CHECK_EQ(sha256Matches(SHA, (const uint8_t*)"abd", 3), false);
	CHECK_EQ(sha256Matches("ba7816bf", (const uint8_t*)"abc", 3), false);	// a truncated expected never matches

	// versions compare numerically per part (update.h's rule, shared with the app's own updater)
	CHECK_EQ(compareVersions("1.10", "1.9"), 1);
	CHECK_EQ(compareVersions("1.9", "1.10"), -1);
	CHECK_EQ(compareVersions("1.2.0", "1.2.0"), 0);
	CHECK_EQ(compareVersions("1.2", "1.2.0"), 0);
	CHECK_EQ(compareVersions("0.5.10", "0.5.9"), 1);
	CHECK_EQ(updateAvailable("1.2.0", "1.3.0"), true);	// the index is higher: show Update
	CHECK_EQ(updateAvailable("1.3.0", "1.3.0"), false);
	CHECK_EQ(updateAvailable("1.3.0", "1.2.9"), false);
	CHECK_EQ(updateAvailable("1.9", "1.10"), true);

	// resolving a source's file against the index URL (design 5.3: relative to it)
	CHECK_EQ(repoResolve("https://repos.example.org/main/index.json", "sources/ember.lua"),
		     std::string("https://repos.example.org/main/sources/ember.lua"));
	CHECK_EQ(repoResolve("https://repos.example.org/main/index.json", "/icons/tide.png"),
		     std::string("https://repos.example.org/icons/tide.png"));
	CHECK_EQ(repoResolve("https://repos.example.org/main/index.json", "https://cdn.example.net/a.lua"),
		     std::string("https://cdn.example.net/a.lua"));	// absolute stays
	CHECK_EQ(repoResolve("https://repos.example.org/main/index.json", "../shared/a.lua"),
		     std::string("https://repos.example.org/shared/a.lua"));
	CHECK_EQ(repoResolve("https://repos.example.org/main/index.json", "./a.lua"),
		     std::string("https://repos.example.org/main/a.lua"));
	CHECK_EQ(repoResolve("https://repos.example.org", "a.lua"), std::string("https://repos.example.org/a.lua"));
	CHECK_EQ(repoResolve("https://h/dir/index.json?v=3", "a.lua"), std::string("https://h/dir/a.lua"));	// the index's query is its own
	CHECK_EQ(repoResolve("https://h/dir/index.json", "a.lua?x=1"), std::string("https://h/dir/a.lua?x=1"));
	CHECK_EQ(repoResolve("http://h/x/index.json", "a.lua"), std::string("http://h/x/a.lua"));
	CHECK_EQ(repoResolve("https://h/index.json", ""), std::string("https://h/index.json"));

	// the shape of a URL this code will hold: http(s), a host, no credentials, no spaces or controls, ≤ 2048
	for (const char* ok : {"https://repos.example.org/index.json", "http://192.168.1.5/index.json",
			       "https://h:8443/a?q=1#frag", "HTTPS://UPPER.example/x"})
		CHECK_EQ(validRepoUrl(ok), true);
	std::string tooLong = "https://h/" + std::string(2048 - 10, 'a');	// exactly 2048 fits ("https://h/" is 10)
	CHECK_EQ(validRepoUrl(tooLong), true);
	tooLong += "a";
	for (const char* no : {"", "https://", "https:///x", "ftp://host/x", "https://user:pass@host/x",
			       "https://host name/x", "https:/x", "not-a-url", "https://a\nb"})
		CHECK_EQ(validRepoUrl(no), false);
	CHECK_EQ(validRepoUrl(tooLong), false);
}

// the pure server readers: OPDS 1.2 Atom feeds and Komga's REST list answers (docs/design/manga.md 5.1)
// Books › Catalogs: a real Calibre content server's answers (9.19, its default library), the book formats in order,
// the file a book is saved as, Digest (RFC 2617's own example) and the host a login may go to
static void testCatalogs()
{
	auto slurp = [](const std::string& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); };
	const std::string F = std::string(BP_TESTS_DIR) + "/fixtures/opds/";
	OpdsFeed root;
	CHECK_EQ(parseOpds(slurp(F + "calibre-root.xml"), root), true);
	CHECK_EQ(root.title, std::string("calibre Library"));
	CHECK_EQ(root.search, std::string("/opds/search/{searchTerms}?library_id=Calibre_Library"));
	CHECK_EQ(root.searchType, std::string("application/atom+xml"));	// a template, not an OpenSearch description
	CHECK_EQ(root.entries.size(), (size_t)5);
	CHECK_EQ(root.entries[0].title, std::string("By Newest"));
	CHECK_EQ(root.entries[0].isBook(), false);
	CHECK_EQ(root.entries[0].nav(), std::string("/opds/navcatalog/4f6e6577657374?library_id=Calibre_Library"));
	CHECK_EQ(root.entries[0].summary, std::string("Books sorted by Date"));

	OpdsFeed newest;
	CHECK_EQ(parseOpds(slurp(F + "calibre-newest.xml"), newest), true);
	CHECK_EQ(newest.entries.size(), (size_t)1);
	const OpdsEntry& b = newest.entries[0];
	CHECK_EQ(b.title, std::string("Quick Start Guide"));
	CHECK_EQ(b.author, std::string("John Schember"));
	CHECK_EQ(b.id, std::string("urn:uuid:02d1d229-edae-4993-9929-fc29b3ed79dc"));
	CHECK_EQ(b.summary, std::string("calibre Quick Start Guide"));	// its xhtml content, as text
	CHECK_EQ(b.issued, std::string(""));	// Calibre's published is the day it was added, not the book's year
	CHECK_EQ(b.isBook(), true);
	std::vector<OpdsLink> offers = b.bookOffers();
	CHECK_EQ(offers.size(), (size_t)1);
	CHECK_EQ(offers[0].href, std::string("/get/epub/1/Calibre_Library"));
	CHECK_EQ(offers[0].length, 55844LL);
	CHECK_EQ(newest.next, std::string(""));

	// the order a page offers: EPUB, PDF, CBZ, CBR, TXT; a shop's links and the formats no reader opens are not offered
	const std::string many = R"X(<feed xmlns="http://www.w3.org/2005/Atom" xmlns:dc="http://purl.org/dc/terms/"
	  xmlns:opensearch="http://a9.com/-/spec/opensearch/1.1/"><id>f</id><title>F</title>
	  <opensearch:totalResults>1204</opensearch:totalResults>
	  <link rel="search" type="application/opensearchdescription+xml" href="/os.xml"/>
	  <link rel="next" type="application/atom+xml;profile=opds-catalog;kind=acquisition" href="?page=2"/>
	  <entry><id>e1</id><title>Frankenstein</title><author><name>Mary Shelley</name></author>
	    <dc:language>en</dc:language><dc:issued>1818</dc:issued>
	    <category term="gothic" label="Gothic"/><category term="sf"/>
	    <link rel="http://opds-spec.org/acquisition/buy" type="application/epub+zip" href="/buy"/>
	    <link rel="http://opds-spec.org/acquisition" type="text/plain; charset=utf-8" href="/a.txt"/>
	    <link rel="http://opds-spec.org/acquisition" type="application/x-mobipocket-ebook" href="/a.mobi"/>
	    <link rel="http://opds-spec.org/acquisition" type="application/pdf" href="/a.pdf" length="2100000"/>
	    <link rel="http://opds-spec.org/acquisition/open-access" type="application/octet-stream" href="/a.cbz"/>
	    <link rel="http://opds-spec.org/acquisition" type="application/epub+zip" href="/a.epub"/>
	    <link rel="http://opds-spec.org/acquisition" type="application/epub+zip" href="/a3.epub"/>
	  </entry>
	  <entry><id>e2</id><title>The Last Man</title>
	    <link rel="http://opds-spec.org/acquisition" type="application/x-mobipocket-ebook" href="/b.mobi"/>
	    <link rel="http://opds-spec.org/acquisition" type="application/vnd.amazon.ebook" href="/b.azw3"/>
	  </entry></feed>)X";
	OpdsFeed f;
	CHECK_EQ(parseOpds(many, f), true);
	CHECK_EQ(f.total, 1204);
	CHECK_EQ(f.searchType, std::string("application/opensearchdescription+xml"));
	CHECK_EQ(f.next, std::string("?page=2"));
	CHECK_EQ(f.entries[0].language, std::string("en"));
	CHECK_EQ(f.entries[0].issued, std::string("1818"));
	CHECK_EQ(f.entries[0].tags, (std::vector<std::string>{"Gothic", "sf"}));
	std::vector<OpdsLink> o = f.entries[0].bookOffers();
	CHECK_EQ(o.size(), (size_t)4);
	if (o.size() == 4)
	{
		CHECK_EQ(o[0].href, std::string("/a.epub"));	// the first EPUB, not the shop's, not the second
		CHECK_EQ(o[1].href, std::string("/a.pdf"));
		CHECK_EQ(o[1].length, 2100000LL);
		CHECK_EQ(o[2].href, std::string("/a.cbz"));	// an octet-stream known by its extension
		CHECK_EQ(o[3].href, std::string("/a.txt"));
	}
	CHECK_EQ(f.entries[1].bookOffers().empty(), true);
	CHECK_EQ(f.entries[1].formatNames(), (std::vector<std::string>{"MOBI", "AZW3"}));
	CHECK_EQ(opdsBookFormat("application/vnd.comicbook-rar", "") == OpdsFormat::Cbr, true);
	CHECK_EQ(std::string(opdsFormatExt(OpdsFormat::Epub)), std::string("epub"));

	// the file's name, as an exFAT card takes it
	CHECK_EQ(catalogBookName("Frankenstein", "Mary Shelley", "epub"), std::string("Frankenstein - Mary Shelley.epub"));
	CHECK_EQ(catalogBookName("What? A \"Title\": Part 1/2", "A <B>", "pdf"), std::string("What A Title - Part 1-2 - A B.pdf"));
	CHECK_EQ(catalogBookName("  ...Dots... ", "", "txt"), std::string("Dots.txt"));
	CHECK_EQ(catalogBookName("", "", "cbz"), std::string("Book.cbz"));
	CHECK_EQ(catalogBookName("Tab\tand\nline", "", "epub"), std::string("Tab and line.epub"));
	std::string longName = exfatName(std::string(200, 'a') + "\xC3\xA9", 201);	// cut inside the é: it goes whole
	CHECK_EQ(longName.size(), (size_t)200);
	CHECK_EQ(catalogFolderName("Home: Calibre"), std::string("Home- Calibre"));
	CHECK_EQ(catalogFolderName("???"), std::string("Catalog"));
	CHECK_EQ(freeFileName("/c/Books/A.epub", [](const std::string& p) { return p == "/c/Books/A.epub" || p == "/c/Books/A (2).epub"; }),
		std::string("/c/Books/A (3).epub"));

	// the folder: the Books folder with the most room, else one made on the first card
	CHECK_EQ(chooseBooksFolder({{"/data/Books", 100}, {"/run/sd2/books", 900}}, "/data"), std::string("/run/sd2/books"));
	CHECK_EQ(chooseBooksFolder({}, "/data"), std::string("/data/Books"));
	CHECK_EQ(chooseBooksFolder({}, ""), std::string(""));

	// Digest: RFC 2617's example, word for word
	HttpChallenge c;
	CHECK_EQ(parseAuthChallenge({"Basic realm=\"x\"", "Digest realm=\"testrealm@host.com\", qop=\"auth,auth-int\", "
		"nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", opaque=\"5ccc069c403ebaf9f0171e9517f40e41\""}, c), true);
	CHECK_EQ(c.scheme, std::string("digest"));
	std::string h = digestAuthorization(c, "Mufasa", "Circle Of Life", "GET", "/dir/index.html", "0a4f113b", 1);
	CHECK_EQ(h.find("response=\"6629fae49393a05397450978507c4ef1\"") != std::string::npos, true);
	CHECK_EQ(h.find("nc=00000001") != std::string::npos, true);
	CHECK_EQ(h.find("opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"") != std::string::npos, true);
	CHECK_EQ(h.find("Circle") == std::string::npos, true);	// the password itself is never in it
	HttpChallenge bc;
	CHECK_EQ(parseAuthChallenge({"Basic realm=\"COPS\""}, bc), true);
	CHECK_EQ(bc.scheme, std::string("basic"));
	CHECK_EQ(basicAuthorization("Aladdin", "open sesame"), std::string("Basic QWxhZGRpbjpvcGVuIHNlc2FtZQ=="));
	HttpChallenge none;
	CHECK_EQ(parseAuthChallenge({"Bearer realm=\"x\"", "Digest realm=\"r\", nonce=\"n\", algorithm=SHA-256"}, none), false);
	HttpChallenge stale;
	CHECK_EQ(parseAuthChallenge({"Digest realm=\"r\", nonce=\"n2\", stale=TRUE"}, stale), true);
	CHECK_EQ(stale.stale, true);

	// whose host a login may go to
	CHECK_EQ(sameOrigin("http://192.168.1.28:8080/opds", "http://192.168.1.28:8080/get/epub/1"), true);
	CHECK_EQ(sameOrigin("http://Calibre.local/opds", "http://calibre.local:80/x"), true);
	CHECK_EQ(sameOrigin("http://calibre.local/opds", "https://calibre.local/x"), false);
	CHECK_EQ(sameOrigin("http://calibre.local/opds", "http://cdn.example/x"), false);
	CHECK_EQ(sameOrigin("http://calibre.local/opds", "http://calibre.local@evil.example/x"), false);
	CHECK_EQ(urlRequestTarget("http://h:8080/get/epub/1?x=1#f"), std::string("/get/epub/1?x=1"));
	CHECK_EQ(urlRequestTarget("http://h"), std::string("/"));
	CHECK_EQ(fillSearchTerms("/opds/search/{searchTerms}?l=1", "mary shelley"), std::string("/opds/search/mary%20shelley?l=1"));

	// the kept list: a book whose file is gone loses its mark
	const std::string T = "/tmp/bp-catalogs-test";
	mkdir(T.c_str(), 0755);
	{
		std::ofstream(T + "/a.epub") << "PK";
		CatalogGot got;
		got.load(T + "/x.got");
		got.set("urn:1", T + "/a.epub");
		got.set("urn:2", T + "/gone.epub");
		got.set("bad\tid", T + "/a.epub");
		CatalogGot again;
		again.load(T + "/x.got");
		CHECK_EQ(again.path("urn:1"), T + "/a.epub");
		CHECK_EQ(again.path("urn:2"), std::string(""));
		CHECK_EQ(again.count(), 1);
		CHECK_EQ(again.all().size(), (size_t)2);
	}
	// a book downloaded in two formats: both are its files (once each); a delete takes those and no other
	{
		std::ofstream(T + "/b.epub") << "PK";
		std::ofstream(T + "/b.pdf") << "%PDF";
		CatalogGot got;
		got.load(T + "/y.got");
		got.set("urn:3", T + "/b.epub");
		got.set("urn:3", T + "/b.pdf");
		got.set("urn:3", T + "/b.pdf");
		got.set("urn:3", T + "/b (2).epub");	// listed, but gone
		got.set("urn:4", T + "/mine2.epub");
		CHECK_EQ(got.paths("urn:3").size(), (size_t)2);
		CHECK_EQ(got.paths("urn:3")[1], T + "/b.pdf");
		CHECK_EQ(got.paths("urn:5").size(), (size_t)0);
		got.drop("urn:3");
		CHECK_EQ(got.path("urn:3"), std::string(""));
		CHECK_EQ(got.all().size(), (size_t)1);
	}
	std::remove((T + "/b.epub").c_str());
	std::remove((T + "/b.pdf").c_str());
	std::remove((T + "/y.got").c_str());
	// a cover's cache name: the URL's hash, stable and apart for another URL
	CHECK_EQ(coverCacheName("http://h/c/1").size(), (size_t)16);
	CHECK_EQ(coverCacheName("http://h/c/1"), coverCacheName("http://h/c/1"));
	{
		// a folder's count, written with the Threading Extensions' real URI
		OpdsFeed f;
		CHECK_EQ(parseOpds("<feed xmlns=\"http://www.w3.org/2005/Atom\" xmlns:thr=\"http://purl.org/syndication/thread/1.0\"><id>x</id><title>t</title>"
			"<entry><id>n</id><title>New</title><link rel=\"subsection\" href=\"/n\" thr:count=\"1204\"/></entry></feed>", f), true);
		CHECK_EQ(f.entries.size(), (size_t)1);
		CHECK_EQ(f.entries[0].links[0].count, 1204);
	}
	CHECK_EQ(coverCacheName("http://h/c/1") != coverCacheName("http://h/c/2"), true);
	std::remove((T + "/a.epub").c_str());
	std::remove((T + "/x.got").c_str());
	rmdir(T.c_str());
}

static void testOpds()
{
	// a Kavita-style navigation feed: prefixed Atom (the prefixes must not matter), a comment, entities, CDATA, an
	// escaped-html summary, and the paging links
	const std::string nav = R"NAV(<?xml version="1.0" encoding="utf-8"?>
<!-- served by Kavita -->
<k:feed xmlns:k="http://www.w3.org/2005/Atom" xmlns:thr="http://purl.org/syndicate/threading">
  <k:id>urn:kavita:opds:libraries</k:id>
  <k:title>The &amp; Catalog</k:title>
  <k:link rel="self" type="application/atom+xml" href="https://srv.example:5000/api/opds/my-library"/>
  <k:link rel="start" type="application/atom+xml;profile=opds-catalog" href="/api/opds"/>
  <k:link rel="search" type="application/opensearchdescription+xml" href="/api/opds/searchdescription.xml"/>
  <k:link rel="next" type="application/atom+xml;profile=opds-catalog" href="/api/opds/my-library?page=2"/>
  <k:link rel="up" type="application/atom+xml;profile=opds-catalog" href="/api/opds"/>
  <k:entry>
    <k:id>urn:kavita:series:11</k:id>
    <k:title>Golden &amp; Silver &#x2014; Vol. 1</k:title>
    <k:author><k:name>Sun &amp; Moon Studio</k:name></k:author>
    <k:updated>2026-11-02T08:00:00Z</k:updated>
    <k:summary>&lt;p&gt;Two &lt;b&gt;siblings&lt;/b&gt;   and a   lantern.&lt;/p&gt;</k:summary>
    <k:link rel="subsection" type="application/atom+xml;profile=opds-catalog;kind=acquisition" href="/api/opds/series/11" thr:count="42"/>
    <k:link rel="http://opds-spec.org/image" type="image/jpeg" href="/api/opds/series/11/cover"/>
  </k:entry>
  <k:entry>
    <k:id>urn:kavita:series:12</k:id>
    <k:title><![CDATA[Quiet Hours & Night Shifts]]></k:title>
    <k:content type="html">&lt;div&gt;&lt;p&gt;A   tale &amp; a tail.&lt;/p&gt;&lt;/div&gt;</k:content>
    <k:link rel="http://opds-spec.org/image/thumbnail" type="image/jpeg" href="covers/12.jpg"/>
  </k:entry>
</k:feed>
)NAV";
	OpdsFeed feed;
	CHECK_EQ(parseOpds(nav, feed), true);
	CHECK_EQ(feed.id, std::string("urn:kavita:opds:libraries"));
	CHECK_EQ(feed.title, std::string("The & Catalog"));
	CHECK_EQ(feed.start, std::string("/api/opds"));
	CHECK_EQ(feed.search, std::string("/api/opds/searchdescription.xml"));
	CHECK_EQ(feed.next, std::string("/api/opds/my-library?page=2"));
	CHECK_EQ(feed.up, std::string("/api/opds"));
	CHECK_EQ(feed.entries.size(), (size_t)2);
	const OpdsEntry& e = feed.entries[0];
	CHECK_EQ(e.id, std::string("urn:kavita:series:11"));
	CHECK_EQ(e.title, std::string("Golden & Silver \xE2\x80\x94 Vol. 1"));
	CHECK_EQ(e.author, std::string("Sun & Moon Studio"));
	CHECK_EQ(e.updated, std::string("2026-11-02T08:00:00Z"));
	CHECK_EQ(e.summary, std::string("Two siblings and a lantern."));	// tags stripped, entities decoded, spaces closed up
	CHECK_EQ(e.links.size(), (size_t)2);
	CHECK_EQ(e.links[0].count, 42);	// thr:count
	CHECK_EQ(e.links[1].count, -1);
	CHECK_EQ(e.nav(), std::string("/api/opds/series/11"));
	CHECK_EQ(e.cover(), std::string("/api/opds/series/11/cover"));
	CHECK_EQ(e.thumbnail(), std::string(""));
	CHECK_EQ(e.acquisition(), std::string(""));
	CHECK_EQ(e.pse(), std::string(""));
	const OpdsEntry& e2 = feed.entries[1];
	CHECK_EQ(e2.title, std::string("Quiet Hours & Night Shifts"));	// CDATA is literal
	CHECK_EQ(e2.summary, std::string("A tale & a tail."));	// from <content type="html">
	CHECK_EQ(e2.thumbnail(), std::string("covers/12.jpg"));
	// every href resolves against the feed's own URL
	CHECK_EQ(opdsResolve("https://srv.example:5000/api/opds/my-library", e2.thumbnail()),
	         std::string("https://srv.example:5000/api/opds/covers/12.jpg"));
	CHECK_EQ(opdsResolve("https://srv.example:5000/api/opds/my-library", feed.next),
	         std::string("https://srv.example:5000/api/opds/my-library?page=2"));

	// an acquisition feed with the Page Streaming Extension, written with a default namespace and a different prefix
	// for PSE: what Komga answers for a series' books
	const std::string acq = R"ACQ(<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:p="http://vaemendis.net/opds-pse/ns">
  <id>urn:komga:series:7:books</id>
  <title>Books of Paper Lanterns</title>
  <link rel="start" type="application/atom+xml;profile=opds-catalog" href="/opds"/>
  <entry>
    <id>urn:komga:book:21</id>
    <title>Chapter One</title>
    <link rel="item" type="application/atom+xml" href="books/21"/>
    <link rel="http://opds-spec.org/acquisition" type="application/pdf" href="/files/21.pdf"/>
    <link rel="http://opds-spec.org/acquisition/cbz" type="application/vnd.comicbook+zip" href="/files/21.cbz"/>
    <link rel="http://vaemendis.net/opds-pse/stream" type="image/jpeg"
          href="/api/series/7/books/21/page/{pageNumber}?width={maxWidth}" p:count="37"/>
  </entry>
  <entry>
    <id>urn:komga:book:22</id>
    <title>Chapter Two</title>
    <link rel="http://opds-spec.org/acquisition" type="application/zip" href="/files/22.zip"/>
    <link rel="http://opds-spec.org/image" type="image/png" href="img/22.png"/>
  </entry>
</feed>
)ACQ";
	OpdsFeed shop;
	CHECK_EQ(parseOpds(acq, shop), true);
	CHECK_EQ(shop.start, std::string("/opds"));
	CHECK_EQ(shop.entries.size(), (size_t)2);
	const OpdsEntry& b = shop.entries[0];
	CHECK_EQ(b.nav(), std::string("books/21"));
	// a comic on a shelf is a zip: the cbz beats the pdf that came first
	CHECK_EQ(b.acquisition(), std::string("/files/21.cbz"));
	CHECK_EQ(b.pse(), std::string("/api/series/7/books/21/page/{pageNumber}?width={maxWidth}"));
	int pseCount = -1;
	for (const OpdsLink& l : b.links)
		if (l.rel == "http://vaemendis.net/opds-pse/stream") pseCount = l.count;
	CHECK_EQ(pseCount, 37);	// p:count, matched by namespace URI not prefix
	CHECK_EQ(shop.entries[1].acquisition(), std::string("/files/22.zip"));
	CHECK_EQ(shop.entries[1].cover(), std::string("img/22.png"));
	CHECK_EQ(shop.entries[1].pse(), std::string(""));
	std::string pageUrl = opdsResolve("https://komga.example/opds/v1/series/7", b.pse());
	CHECK_EQ(pageUrl, std::string("https://komga.example/api/series/7/books/21/page/{pageNumber}?width={maxWidth}"));
	CHECK_EQ(opdsPseUrl(pageUrl, 12, 900),
	         std::string("https://komga.example/api/series/7/books/21/page/12?width=900"));
	CHECK_EQ(opdsPseUrl("/s/21/%7BpageNumber%7D?w=%7BmaxWidth%7D", 3, 640), std::string("/s/21/3?w=640"));

	// opdsResolve, one case per shape a server actually writes
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "http://cdn.x/a.jpg"), std::string("http://cdn.x/a.jpg"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "sub/x"), std::string("http://h:80/opds/sub/x"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "../x"), std::string("http://h:80/x"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "a/../b"), std::string("http://h:80/opds/b"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "/api/x"), std::string("http://h:80/api/x"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library?a=1&b=2", "?c=3"), std::string("http://h:80/opds/library?c=3"));
	CHECK_EQ(opdsResolve("http://h:80/opds/", "x"), std::string("http://h:80/opds/x"));
	CHECK_EQ(opdsResolve("http://h:80", "x"), std::string("http://h:80/x"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", "//cdn.x/y"), std::string("http://cdn.x/y"));
	CHECK_EQ(opdsResolve("http://h:80/opds/library", ""), std::string("http://h:80/opds/library"));

	// Kavita's reading-state marks before an entry's title go (the font has no glyph for them); a title of marks stays
	{
		OpdsFeed k;
		CHECK_EQ(parseOpds("<feed xmlns=\"http://www.w3.org/2005/Atom\"><id>f</id><title>F</title>"
			"<entry><id>1</id><title>\xE2\x97\x91 Saga - Chapter 1</title></entry>"
			"<entry><id>2</id><title>\xE2\xAD\x98 Saga - Chapter 2</title></entry>"
			"<entry><id>3</id><title>\xE2\xAC\xA4  Saga - Chapter 3</title></entry>"
			"<entry><id>4</id><title>\xE2\x97\x91</title></entry>"
			"<entry><id>5</id><title>Plain \xE2\x97\x91 inside</title></entry></feed>", k), true);
		CHECK_EQ(k.entries.size(), (size_t)5);
		CHECK_EQ(k.entries[0].title, std::string("Saga - Chapter 1"));
		CHECK_EQ(k.entries[1].title, std::string("Saga - Chapter 2"));
		CHECK_EQ(k.entries[2].title, std::string("Saga - Chapter 3"));
		CHECK_EQ(k.entries[3].title, std::string("\xE2\x97\x91"));
		CHECK_EQ(k.entries[4].title, std::string("Plain \xE2\x97\x91 inside"));
		// an id given twice (Kavita's Continue Reading copy first): the later one stays, in its place
		OpdsFeed d;
		CHECK_EQ(parseOpds("<feed xmlns=\"http://www.w3.org/2005/Atom\"><id>f</id><title>F</title>"
			"<entry><id>2</id><title>Continue Reading from: Ch 1</title></entry>"
			"<entry><id>2</id><title>Ch 1</title></entry><entry><id>1</id><title>Ch 2</title></entry>"
			"<entry><title>no id</title></entry><entry><title>no id</title></entry></feed>", d), true);
		CHECK_EQ(d.entries.size(), (size_t)4);
		CHECK_EQ(d.entries[0].title, std::string("Ch 1"));
		CHECK_EQ(d.entries[1].title, std::string("Ch 2"));
	}

	// not a feed, in every way a body can fail to be one
	OpdsFeed no;
	CHECK_EQ(parseOpds("", no), false);
	CHECK_EQ(parseOpds("no xml at all", no), false);
	CHECK_EQ(parseOpds("<rss><channel><title>RSS, not Atom</title></channel></rss>", no), false);
	CHECK_EQ(parseOpds(R"(<ComicInfo><Series>S</Series></ComicInfo>)", no), false);
	// truncated input answers false at every cut, and crashes at none (stop short of the feed's own close)
	for (size_t cut = 4; cut + 12 < nav.size(); cut += 37)
	{
		OpdsFeed part;
		CHECK_EQ(parseOpds(nav.substr(0, cut), part), false);
	}
	// an empty feed is still a feed
	OpdsFeed tiny;
	CHECK_EQ(parseOpds(R"(<feed xmlns="http://www.w3.org/2005/Atom" xmlns:t="http://www.w3.org/2005/Atom"/>)", tiny),
	         true);
	CHECK_EQ(tiny.entries.size(), (size_t)0);
	// over 8 MB is refused rather than cut short
	CHECK_EQ(parseOpds(std::string((8u << 20) + 1, 'x'), no), false);
	// and a runaway feed is capped at 10 000 entries
	std::string many = R"(<feed xmlns="http://www.w3.org/2005/Atom">)";
	for (int i = 0; i < 10001; i++) many += "<entry><id>x" + std::to_string(i) + "</id></entry>";
	many += "</feed>";
	OpdsFeed capped;
	CHECK_EQ(parseOpds(many, capped), true);
	CHECK_EQ(capped.entries.size(), (size_t)10000);

	// Komga REST: a page of series, with its extra fields (booksCount, flags) unknown but harmless
	std::vector<KomgaItem> items;
	int totalPages = -1;
	const std::string kgSeries = R"JSON({"content":[
	  {"id":"01HXYZ","name":"Paper Lanterns","numberSort":1.0,"booksCount":12,
	   "metadata":{"title":"Paper Lanterns","status":"ONGOING","authors":[{"name":"Sun & Moon Studio"}]}},
	  {"id":"01JABC","metadata":{"title":"Quiet Hours"}}
	],"page":0,"pageSize":2,"totalPages":3,"totalElements":5,"empty":false,"first":true,"last":false,"filtered":false})JSON";
	CHECK_EQ(parseKomgaPage(kgSeries, items, totalPages), true);
	CHECK_EQ(totalPages, 3);
	CHECK_EQ(items.size(), (size_t)2);
	CHECK_EQ(items[0].id, std::string("01HXYZ"));
	CHECK_EQ(items[0].name, std::string("Paper Lanterns"));
	CHECK_EQ(items[0].number, std::string(""));
	CHECK_EQ(items[0].numberSort, 1.0);
	CHECK_EQ(items[0].pages, -1);
	CHECK_EQ(items[1].name, std::string("Quiet Hours"));	// no name on the item: the metadata title stands in

	// a page of books: metadata.number/numberSort, the media's page count (object form in old Komga, array in new),
	// JSON string escapes incl. a surrogate pair
	items.clear();
	const std::string kgBooks = R"JSON({"content":[
	  {"id":"01BOOK1","name":"Book One","metadata":{"number":"1","numberSort":1.5},
	   "media":{"pagesCount":24,"size":1000000,"format":"CBZ"}},
	  {"id":"01BOOK2","name":"Ch\u00e9ri \uD83D\uDE00 Two","metadata":{"number":"1.5","summary":"a \"quoted\" tale"},
	   "media":[{"pages":38,"width":800,"height":1200,"biTDepth":8,"colorType":"COLOR"}]}
	],"page":0,"pageSize":20,"totalPages":1,"totalElements":2,"empty":false})JSON";
	CHECK_EQ(parseKomgaPage(kgBooks, items, totalPages), true);
	CHECK_EQ(totalPages, 1);
	CHECK_EQ(items.size(), (size_t)2);
	CHECK_EQ(items[0].number, std::string("1"));
	CHECK_EQ(items[0].numberSort, 1.5);
	CHECK_EQ(items[0].pages, 24);
	CHECK_EQ(items[1].number, std::string("1.5"));
	CHECK_EQ(items[1].numberSort, -1.0);
	CHECK_EQ(items[1].pages, 38);
	CHECK_EQ(items[1].name, std::string("Ch\xC3\xA9ri \xF0\x9F\x98\x80 Two"));

	// malformed JSON is false without a crash; items untouched
	std::vector<KomgaItem> keep;
	int t2 = 0;
	CHECK_EQ(parseKomgaPage("{", keep, t2), false);
	CHECK_EQ(parseKomgaPage("not json", keep, t2), false);
	CHECK_EQ(parseKomgaPage("[1,2]", keep, t2), false);	// not an object
	CHECK_EQ(parseKomgaPage("{}", keep, t2), false);	// no content array
	CHECK_EQ(parseKomgaPage(R"({"content":"oops"})", keep, t2), false);
	CHECK_EQ(parseKomgaPage(R"({"content":[{"id":)", keep, t2), false);
	CHECK_EQ(parseKomgaPage(R"({"content":[{"broken]")", keep, t2), false);
	CHECK_EQ(parseKomgaPage(std::string("{\"content\":[[") + std::string(400, '[') + std::string(400, ']') + "]]}", keep, t2),
	         false);	// nested deeper than the reader trusts
	CHECK_EQ(parseKomgaPage(std::string((8u << 20) + 1, 'x'), keep, t2), false);
	CHECK_EQ(keep.size(), (size_t)0);
	// the cap is shared with feeds
	std::string manyKg = "{\"content\":[";
	for (int i = 0; i < 10001; i++) manyKg += i ? ",{\"id\":\"x\"}" : "{\"id\":\"x\"}";
	manyKg += "],\"totalPages\":1}";
	std::vector<KomgaItem> manyItems;
	CHECK_EQ(parseKomgaPage(manyKg, manyItems, t2), true);
	CHECK_EQ(manyItems.size(), (size_t)10000);

	// joined without doubling or dropping the slash, however the user typed the server's address
	CHECK_EQ(komgaUrl("https://komga.example", "/api/v1/series"), std::string("https://komga.example/api/v1/series"));
	CHECK_EQ(komgaUrl("https://komga.example/", "/api/v1/series"), std::string("https://komga.example/api/v1/series"));
	CHECK_EQ(komgaUrl("https://komga.example/", "api/v1/series"), std::string("https://komga.example/api/v1/series"));
	CHECK_EQ(komgaUrl("https://komga.example//", "api/v1"), std::string("https://komga.example/api/v1"));
	CHECK_EQ(komgaUrl("https://komga.example/", ""), std::string("https://komga.example"));
	CHECK_EQ(komgaUrl("", "/api/v1/books"), std::string("/api/v1/books"));
}

// the CBZ writer: what a download becomes on the card, read back with the reader that will open it
static void testCbzWrite()
{
	const std::string P = std::string(BP_TESTS_DIR) + "/pages/";
	const std::string jpgP = P + "page.jpg", pngP = P + "page.png";
	auto file = [](const std::string& path)
	{
		std::ifstream f(path, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	};
	const std::vector<uint8_t> jpg = file(jpgP), png = file(pngP);
	CHECK_EQ(jpg.empty(), false);
	CHECK_EQ(png.empty(), false);
	std::vector<uint8_t> out;

	char tmpl[] = "/tmp/bp-cbzwrite-XXXXXX";
	char* made = mkdtemp(tmpl);
	CHECK_EQ(made != nullptr, true);
	if (!made) return;
	const std::string D = made;

	ComicInfo c;
	c.series = "Test Series";
	c.number = "3";
	c.volume = 1;
	c.title = "Chapter Three";
	c.pageCount = 3;
	c.rightToLeft = true;
	c.summary = "A page & a half";
	c.sourceId = "komga";
	c.seriesKey = "abc-123";
	const std::string xml = writeComicInfo(c);

	// a chapter: three pages added with addFile and the metadata with add; a stale .part must not survive
	const std::string chapter = D + "/ch.cbz";
	{ std::ofstream stale(chapter + ".part"); stale << "half a download from a crashed run"; }
	{
		CbzWriter w;
		CHECK_EQ(w.addFile("001.jpg", jpgP), false);	// nothing open yet
		CHECK_EQ(w.error().empty(), false);
		CHECK_EQ(w.open(chapter), true);
		CHECK_EQ(w.open(chapter), false);			// one archive at a time
		CHECK_EQ(w.addFile("001.jpg", jpgP), true);
		CHECK_EQ(w.addFile("002.png", pngP), true);
		CHECK_EQ(w.addFile("003.jpg", jpgP), true);
		CHECK_EQ(w.add("ComicInfo.xml", (const uint8_t*)xml.data(), xml.size()), true);
		CHECK_EQ(w.add("001.jpg", png.data(), png.size()), false);	// a name already in the archive
		CHECK_EQ(w.error().empty(), false);
		CHECK_EQ(w.add("../escape.jpg", png.data(), png.size()), false);	// would leave the folder
		CHECK_EQ(w.add("/abs.jpg", png.data(), png.size()), false);
		CHECK_EQ(w.add("a\\b.jpg", png.data(), png.size()), false);
		CHECK_EQ(w.add("", png.data(), png.size()), false);
		CHECK_EQ(w.addFile("nope.jpg", D + "/no-such-file"), false);	// a source that isn't there
		CHECK_EQ(w.error().empty(), false);
		CHECK_EQ(w.finish(), true);
		CHECK_EQ(w.add("late.jpg", png.data(), png.size()), false);	// finished: the archive is closed
	}

	// reads back with the same reader a chapter uses: byte-identical entries, stored not deflated
	Cbz z;
	CHECK_EQ(z.open(chapter), true);
	CHECK_EQ(z.error().empty(), true);
	CHECK_EQ(z.entries().size(), (size_t)4);
	CHECK_EQ(z.pages(), (std::vector<std::string>{"001.jpg", "002.png", "003.jpg"}));
	for (const CbzEntry& e : z.entries())
	{
		CHECK_EQ(e.method, (uint32_t)0);
		CHECK_EQ(e.packed, e.size);	// stored: nothing was compressed away
	}
	CHECK_EQ(z.read("001.jpg", out) && out == jpg, true);
	CHECK_EQ(z.read("002.png", out) && out == png, true);
	CHECK_EQ(z.read("003.jpg", out) && out == jpg, true);
	CHECK_EQ(z.read("ComicInfo.xml", out) && std::string(out.begin(), out.end()) == xml, true);
	ComicInfo c2;
	CHECK_EQ(parseComicInfo(std::string(out.begin(), out.end()), c2), true);
	CHECK_EQ(c2.series, std::string("Test Series"));
	CHECK_EQ(c2.number, std::string("3"));
	CHECK_EQ(c2.volume, 1);
	CHECK_EQ(c2.title, std::string("Chapter Three"));
	CHECK_EQ(c2.pageCount, 3);
	CHECK_EQ(c2.rightToLeft, true);
	CHECK_EQ(c2.summary, std::string("A page & a half"));
	CHECK_EQ(c2.sourceId, std::string("komga"));
	CHECK_EQ(c2.seriesKey, std::string("abc-123"));
	z.close();
	// the .part was renamed into place: no half chapter is left behind
	{ std::ifstream t(chapter + ".part"); CHECK_EQ(t.good(), false); }

	// a UTF-8 name: bit 11 set on it and not on the ASCII one, and it reads back as it was written
	{
		const std::string jp = "\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88 page.jpg";	// "Test page.jpg"
		CbzWriter w;
		CHECK_EQ(w.open(D + "/utf.cbz"), true);
		CHECK_EQ(w.add("001.jpg", jpg.data(), jpg.size()), true);
		CHECK_EQ(w.add(jp, jpg.data(), jpg.size()), true);
		CHECK_EQ(w.finish(), true);
		// the second entry's local header follows the first's (30 bytes + a 7-byte name) and its data, and
		// the flags sit 6 in from the signature
		const std::vector<uint8_t> raw = file(D + "/utf.cbz");
		const size_t second = 30 + 7 + jpg.size();
		CHECK_EQ(raw[second] == 'P' && raw[second + 1] == 'K' && raw[second + 2] == 3 && raw[second + 3] == 4, true);
		CHECK_EQ(raw[6] | (raw[7] << 8), 0);
		CHECK_EQ(raw[second + 6] | (raw[second + 7] << 8), 0x800);
		CHECK_EQ((int)raw[second + 30], 0xE3);	// the raw UTF-8 name starts here
		Cbz u;
		CHECK_EQ(u.open(D + "/utf.cbz"), true);
		CHECK_EQ(u.entries().size(), (size_t)2);
		CHECK_EQ(u.pages(), (std::vector<std::string>{"001.jpg", jp}));	// the extension past the Japanese counts
		CHECK_EQ(u.read(jp, out) && out == jpg, true);
		CHECK_EQ(u.read("001.jpg", out) && out == jpg, true);
	}

	// abort() leaves neither the archive nor its .part, and a dropped writer aborts by itself
	{
		CbzWriter w;
		CHECK_EQ(w.open(D + "/aborted.cbz"), true);
		CHECK_EQ(w.addFile("001.jpg", jpgP), true);
		w.abort();
		std::ifstream a(D + "/aborted.cbz"), b(D + "/aborted.cbz.part");
		CHECK_EQ(a.good(), false);
		CHECK_EQ(b.good(), false);
		CHECK_EQ(w.open(D + "/left.cbz"), true);	// reusable after an abort
		CHECK_EQ(w.add("001.jpg", jpg.data(), jpg.size()), true);
	}	// w goes out of scope half-written
	{ std::ifstream b(D + "/left.cbz.part"); CHECK_EQ(b.good(), false); }
	{ std::ifstream a(D + "/left.cbz"); CHECK_EQ(a.good(), false); }

	// the entry cap: a chapter never has this many, and the reader would refuse them (no ZIP64)
	{
		CbzWriter w;
		CHECK_EQ(w.open(D + "/cap.cbz"), true);
		for (int k = 0; k < 10000; k++)
			CHECK_EQ(w.add(std::to_string(k) + ".jpg", nullptr, 0), true);
		CHECK_EQ(w.add("10000.jpg", nullptr, 0), false);
		CHECK_EQ(w.error().empty(), false);
		w.abort();
	}

	// an empty archive is a valid one: Cbz opens it and finds no pages
	{
		CbzWriter w;
		CHECK_EQ(w.open(D + "/empty.cbz"), true);
		CHECK_EQ(w.finish(), true);
		Cbz e;
		CHECK_EQ(e.open(D + "/empty.cbz"), true);
		CHECK_EQ(e.entries().empty(), true);
		CHECK_EQ(e.pages().empty(), true);
	}

	for (const char* n : {"ch.cbz", "utf.cbz", "cap.cbz", "empty.cbz"}) std::remove((D + "/" + n).c_str());
	rmdir(D.c_str());
}

// the manga pages' pure decisions: a generated cover's colours, what Resume opens, how old a History row reads
// Book's pairing: two pages to a screen, a wide page (a double-page spread) alone across both panels
static std::string bookScreensText(const std::vector<char>& wide)
{
	std::string out;
	for (const auto& s : mangaBookScreens(wide))
		out += (out.empty() ? "" : " ") + (s.spread ? "[" + std::to_string(s.first) + "]"
			: s.count == 2 ? std::to_string(s.first) + "-" + std::to_string(s.first + 1) : std::to_string(s.first));
	return out;
}

static MangaBookScreen bookScr(int first, int count, bool spread)
{
	MangaBookScreen s;
	s.first = first;
	s.count = count;
	s.spread = spread;
	return s;
}

static void testMangaBookSpreadFirstMiddleLast()
{
	// the first page is never wide (a cover): a wide size there pairs as normal
	CHECK_EQ(mangaBookWide(0, 2000, 1000), false);
	CHECK_EQ(mangaBookWide(2, 1200, 1000), true);
	CHECK_EQ(mangaBookWide(2, 1100, 1000), false);
	CHECK_EQ(mangaBookWide(2, 0, 0), false);
	// a spread second: the cover sits alone before it
	CHECK_EQ(bookScreensText({0, 1, 0, 0}), std::string("0 [1] 2-3"));
	// in the middle at an even place: the page before it is alone; pairing restarts after it
	CHECK_EQ(bookScreensText({0, 0, 1, 0, 0, 0}), std::string("0-1 [2] 3-4 5"));
	CHECK_EQ(bookScreensText({0, 0, 0, 1, 0}), std::string("0-1 2 [3] 4"));
	// last
	CHECK_EQ(bookScreensText({0, 0, 0, 1}), std::string("0-1 2 [3]"));
	CHECK_EQ(bookScreensText({0, 0, 1}), std::string("0-1 [2]"));
}

static void testMangaBookSpreadsInARowAndOddCounts()
{
	CHECK_EQ(bookScreensText({0, 0, 1, 1, 0}), std::string("0-1 [2] [3] 4"));
	// the brief's chapter: tall, tall, WIDE, tall, WIDE, WIDE, tall
	CHECK_EQ(bookScreensText({0, 0, 1, 0, 1, 1, 0}), std::string("0-1 [2] 3 [4] [5] 6"));
	CHECK_EQ(bookScreensText({0, 0, 0}), std::string("0-1 2"));
	CHECK_EQ(bookScreensText({0}), std::string("0"));
	CHECK_EQ(bookScreensText({}), std::string(""));
	// stepping: the screen before, and the one holding a page
	std::vector<char> w{0, 0, 1, 0, 1, 1, 0};
	CHECK_EQ(mangaBookScreenOf(w, 1) == bookScr(0, 2, false), true);
	CHECK_EQ(mangaBookScreenOf(w, 5) == bookScr(5, 1, true), true);
	CHECK_EQ(mangaBookScreenBefore(w, 3) == bookScr(2, 1, true), true);
	CHECK_EQ(mangaBookScreenBefore(w, 2) == bookScr(0, 2, false), true);
	CHECK_EQ(mangaBookScreenBefore(w, 0) == bookScr(0, 2, false), true);
	// a screen a one-page move realigned (starting at 1) goes back to page 0 alone, not to 0-1 over itself
	std::vector<char> t(6, 0);
	CHECK_EQ(mangaBookScreenBefore(t, 1) == bookScr(0, 1, false), true);
	CHECK_EQ(mangaBookScreenFrom(t, 5) == bookScr(5, 1, false), true);
}

static void testMangaBookSpreadRtl()
{
	// right to left flips only the panels the pages go on: the pairing has no direction, and a spread is one box
	// across both panels whose left half stays on the left (the turn that stands the page upright keeps it so)
	std::vector<char> w{0, 0, 1, 0, 1, 1, 0};
	CHECK_EQ(bookScreensText(w), std::string("0-1 [2] 3 [4] [5] 6"));
	CHECK_EQ(mangaBookEarlierOnTop(MANGA_BOOK_LEFT, false) != mangaBookEarlierOnTop(MANGA_BOOK_LEFT, true), true);
}

static void testMangaChapterTag()
{
	// the page tag's chapter: its number, one read from the title, else the title cut short; none without chapters
	CHECK_EQ(mangaChapterTag(12, "Whatever", 30), std::string("Ch. 12"));
	CHECK_EQ(mangaChapterTag(12.5, "", 30), std::string("Ch. 12.5"));
	CHECK_EQ(mangaChapterTag(-1, "Chapter 7", 9), std::string("Ch. 7"));
	CHECK_EQ(mangaChapterTag(0, "Vol.2 Ch.15.5 - The road", 9), std::string("Ch. 15.5"));
	CHECK_EQ(mangaChapterTag(-1, "Prologue", 9), std::string("Prologue"));
	CHECK_EQ(mangaChapterTag(-1, "A very long chapter name indeed", 9), std::string("A very long ch\xE2\x80\xA6"));
	CHECK_EQ(mangaChapterTag(-1, "Chapter 7", 0), std::string(""));
	CHECK_EQ(mangaChapterTag(-1, "Bunny", 1), std::string("Bunny"));
}

static void testMangaBookSpreadKnownLate()
{
	// sizes unknown at the open: all normal, reopening at page 5 shows 4-5
	std::vector<char> w(8, 0);
	MangaBookScreen cur = mangaBookScreenOf(w, 5);
	CHECK_EQ(cur == bookScr(4, 2, false), true);
	// page 2 turns out wide: the walk ahead of the reader changes, the current screen (held by its first) doesn't
	w[2] = 1;
	CHECK_EQ(bookScreensText(w), std::string("0-1 [2] 3-4 5-6 7"));
	CHECK_EQ(mangaBookScreenFrom(w, cur.first) == cur, true);
	// back from it: the walk's screen before page 4, cut to end at 3
	CHECK_EQ(mangaBookScreenBefore(w, 4) == bookScr(3, 1, false), true);
	// the current screen's second page turns out wide: the screen keeps its start and holds page 4 alone
	w[5] = 1;
	CHECK_EQ(mangaBookScreenFrom(w, 4) == bookScr(4, 1, false), true);
	CHECK_EQ(mangaBookScreenFrom(w, 5) == bookScr(5, 1, true), true);
}

// Book's zoom: both panels one picture; a pair's column has the hinge's gap in it, a spread's none
static void testMangaBookZoomSteps()
{
	CHECK_EQ(mangaBookZoomStep(1, 1), 1.5);
	CHECK_EQ(mangaBookZoomStep(1.5, 1), 2.0);
	CHECK_EQ(mangaBookZoomStep(2, 1), 3.0);
	CHECK_EQ(mangaBookZoomStep(3, 1), 3.0);
	CHECK_EQ(mangaBookZoomStep(3, -1), 2.0);
	CHECK_EQ(mangaBookZoomStep(1, -1), 1.0);
	// the key that is up as held zooms in, either hold
	CHECK_EQ(mangaBookZoomKey(MANGA_BOOK_LEFT, 1), 1);
	CHECK_EQ(mangaBookZoomKey(MANGA_BOOK_LEFT, -1), -1);
	CHECK_EQ(mangaBookZoomKey(MANGA_BOOK_RIGHT, -1), 1);
	CHECK_EQ(mangaBookZoomKey(MANGA_BOOK_RIGHT, 1), -1);
}

static void testMangaBookZoomClampPairWithHinge()
{
	// panels 640x480, a 36 px gap: the column is 996 high; two pages fill it from 0 to 996 and 40 px in at the sides
	double W = 640, H = 2 * 480 + 36;
	MangaBookArea a{40, 0, 560, H};
	MangaBookZoom fit = mangaBookZoomClamp({}, a, W, H);
	CHECK_EQ(fit.ox, 0.0);
	CHECK_EQ(fit.oy, 0.0);
	// 200% about the hinge's middle: the hinge stays put
	MangaBookZoom z = mangaBookZoomTo(fit, 2, W / 2, H / 2, a, W, H);
	CHECK_EQ(z.z, 2.0);
	CHECK_EQ(z.oy, -H / 2);
	CHECK_EQ(z.ox, -W / 2);
	// panned far: no empty edge, across the whole column including the gap (one picture, both panels in step)
	MangaBookZoom far = mangaBookPan(z, 5000, -5000, a, W, H);
	CHECK_EQ(far.ox, -40.0 * 2);
	CHECK_EQ(far.oy, H - H * 2);
	CHECK_EQ(mangaBookZoomAtEnd(far, 1, a, W, H), true);
	CHECK_EQ(mangaBookZoomAtEnd(far, -1, a, W, H), false);
	CHECK_EQ(mangaBookZoomAtEnd(z, 1, a, W, H), false);
	// back to the fit: centred again
	MangaBookZoom back = mangaBookZoomTo(far, 1, 100, 100, a, W, H);
	CHECK_EQ(back.ox, 0.0);
	CHECK_EQ(back.oy, 0.0);
}

// GitHub #23: a lone page before a spread is one of two slots: zoomed, it stays on its own screen
static void testMangaBookZoomLonePage()
{
	double W = 640, H = 480, gap = 36, C = 2 * H + gap;
	MangaBookArea page{40, 0, 560, H};	// a tall page fitted in its panel (top slot)
	for (bool onTop : {true, false})
	{
		MangaBookArea pg = onTop ? page : MangaBookArea{40, H + gap, 560, H};
		MangaBookArea a = mangaBookLoneArea(pg, onTop, H, gap);
		// same as a pair: the whole column, whichever side the page is on
		CHECK_EQ(a.y, 0.0);
		CHECK_EQ(a.h, C);
		CHECK_EQ(a.x, 40.0);
		for (double z : {1.5, 2.0, 3.0})
		{
			// pinch about the page's own screen: it must not recentre across the hinge
			double ay = onTop ? H / 2 : H + gap + H / 2;
			MangaBookZoom v = mangaBookZoomTo({}, z, W / 2, ay, a, W, C);
			// the view equals the one a pair gives (the zoom about the page's own screen, not a recentre)
			CHECK_EQ(v.oy <= 0.0, true);
			// panning clamps exactly as a pair's would
			MangaBookZoom pairV = mangaBookZoomTo({}, z, W / 2, ay, MangaBookArea{40, 0, 560, C}, W, C);
			MangaBookZoom far = mangaBookPan(v, 1e6, 1e6, a, W, C), pfar = mangaBookPan(pairV, 1e6, 1e6, MangaBookArea{40, 0, 560, C}, W, C);
			CHECK_EQ(far.oy, pfar.oy);
			CHECK_EQ(far.ox, pfar.ox);
			CHECK_EQ(far.oy, 0.0);
		}
		// at the fit it is centred as a pair's: z 1, no offset
		MangaBookZoom fit = mangaBookZoomClamp({}, a, W, C);
		CHECK_EQ(fit.oy, 0.0);
	}
	// without the blank slot (the old area) the 1.5x view recentred: the page straddled the hinge
	MangaBookZoom old = mangaBookZoomClamp({1.5, 0, 0}, page, W, C);
	CHECK_EQ(old.oy > 0, true);
}

static void testMangaBookZoomClampSpreadNoHinge()
{
	// a spread over 2 panels and no gap (960 high): a 1600x1200 page turned is
	// 1200x1600, fitted in 640x960 as 640x853, centred (53 px above and below)
	double W = 640, H = 960, h = 640.0 * 1600 / 1200;
	MangaBookArea a{0, (H - h) / 2, 640, h};
	MangaBookZoom z = mangaBookZoomTo({}, 1.5, W / 2, H / 2, a, W, H);
	// 1.5x: 1280 tall, more than the column, so it pans from its top to its foot only
	MangaBookZoom top = mangaBookPan(z, 0, 1e6, a, W, H);
	MangaBookZoom foot = mangaBookPan(z, 0, -1e6, a, W, H);
	CHECK_EQ(top.oy, -a.y * 1.5);
	CHECK_EQ(foot.oy, H - (a.y + h) * 1.5);
	CHECK_EQ(top.oy + a.y * 1.5, 0.0);	// the picture's top at the top panel's top
	// at 1.0 the area is smaller than the column: centred, panning does nothing
	MangaBookZoom one = mangaBookPan({}, 30, 30, a, W, H);
	CHECK_EQ(one.ox, 0.0);
	CHECK_EQ(one.oy, 0.0);
}

// Layout and Reading mode are independent: Book reads a Vertical scroll in pages without rewriting what was chosen
static void testMangaModeInLayout()
{
	// every mode reads as set outside Book
	for (int m = 0; m < MANGA_MODES; m++)
		for (int dir : {MANGA_RTL, MANGA_LTR}) CHECK_EQ(mangaModeIn(m, MANGA_BOOK_OFF, dir), m);
	// Book: the directions as set; a Vertical scroll in pages, in the direction given
	for (int book : {MANGA_BOOK_LEFT, MANGA_BOOK_RIGHT})
	{
		CHECK_EQ(mangaModeIn(MANGA_RTL, book, MANGA_LTR), MANGA_RTL);
		CHECK_EQ(mangaModeIn(MANGA_LTR, book, MANGA_RTL), MANGA_LTR);
		CHECK_EQ(mangaModeIn(MANGA_STRIP, book, MANGA_RTL), MANGA_RTL);
		CHECK_EQ(mangaModeIn(MANGA_STRIP, book, MANGA_LTR), MANGA_LTR);
		CHECK_EQ(mangaModeIn(MANGA_STRIP, book, MANGA_STRIP), MANGA_RTL);	// (never a strip in Book)
	}
	CHECK_EQ(mangaModeIn(7, MANGA_BOOK_OFF, MANGA_RTL), MANGA_STRIP);	// (out of range: the default)
	// the direction Book takes for a Vertical scroll: the setting's when it is one
	CHECK_EQ(mangaBookDirection(MANGA_LTR), MANGA_LTR);
	CHECK_EQ(mangaBookDirection(MANGA_RTL), MANGA_RTL);
	CHECK_EQ(mangaBookDirection(MANGA_STRIP), MANGA_RTL);
}

// the owner's bug: Vertical scroll, Book, then One screen or Fullscreen must be Vertical scroll again
static void testMangaModeKeptThroughBook()
{
	for (int set = 0; set < MANGA_MODES; set++)
		for (int book : {MANGA_BOOK_LEFT, MANGA_BOOK_RIGHT})
		{
			// into Book: the series keeps the mode chosen beside the hold
			std::string kept = mangaReadingModeId(set, book);
			int m = -1, b = -1;
			CHECK_EQ(parseMangaReadingMode(kept, m, b), true);
			CHECK_EQ(m, set);
			CHECK_EQ(b, book);
			CHECK_EQ(mangaModeIn(m, b, MANGA_RTL) != MANGA_STRIP, true);	// (Book reads in pages)
			// out of Book (to One screen or Fullscreen: the same call): exactly what was chosen
			kept = mangaReadingModeId(m, MANGA_BOOK_OFF);
			CHECK_EQ(parseMangaReadingMode(kept, m, b), true);
			CHECK_EQ(mangaModeIn(m, b, MANGA_RTL), set);
		}
	// View's value names the mode chosen in every layout, and what Book does with a Vertical scroll
	CHECK_EQ(mangaModeLabel(MANGA_STRIP, MANGA_BOOK_OFF), std::string("Vertical scroll"));
	CHECK_EQ(mangaModeLabel(MANGA_STRIP, MANGA_BOOK_LEFT), std::string("Vertical scroll (paged)"));
	CHECK_EQ(mangaModeNote(MANGA_STRIP, MANGA_BOOK_LEFT), std::string("Scrolls again outside Book"));
	CHECK_EQ(mangaModeNote(MANGA_STRIP, MANGA_BOOK_OFF), std::string(""));
	CHECK_EQ(mangaModeNote(MANGA_RTL, MANGA_BOOK_LEFT), std::string(""));
	CHECK_EQ(mangaModeLabel(MANGA_RTL, MANGA_BOOK_RIGHT), std::string("Right to left"));
	CHECK_EQ(mangaModeLabel(MANGA_LTR, MANGA_BOOK_OFF), std::string("Left to right"));
}

static void testMangaUiLogic()
{
	// Book (issue #7): the store's string, which panel gets the spread's first page, the turn, the keys, a swipe
	{
		int m = -1, b = -1;
		CHECK_EQ(parseMangaReadingMode("rtl/book-left", m, b), true);
		CHECK_EQ(m, MANGA_RTL);
		CHECK_EQ(b, MANGA_BOOK_LEFT);
		CHECK_EQ(parseMangaReadingMode("ltr/book-right", m, b) && m == MANGA_LTR && b == MANGA_BOOK_RIGHT, true);
		CHECK_EQ(parseMangaReadingMode("ltr", m, b) && m == MANGA_LTR && b == MANGA_BOOK_OFF, true);
		// (a Vertical scroll series in Book keeps both: the layout doesn't rewrite the mode)
		CHECK_EQ(parseMangaReadingMode("strip/book-left", m, b) && m == MANGA_STRIP && b == MANGA_BOOK_LEFT, true);
		CHECK_EQ(!parseMangaReadingMode("", m, b), true);
		CHECK_EQ(!parseMangaReadingMode("sideways", m, b), true);
		CHECK_EQ(mangaReadingModeId(MANGA_RTL, MANGA_BOOK_LEFT), std::string("rtl/book-left"));
		CHECK_EQ(mangaReadingModeId(MANGA_LTR, MANGA_BOOK_OFF), std::string("ltr"));
		CHECK_EQ(mangaReadingModeId(MANGA_STRIP, MANGA_BOOK_RIGHT), std::string("strip/book-right"));
		CHECK_EQ(mangaReadingModeId(MANGA_STRIP, MANGA_BOOK_OFF), std::string("strip"));
		for (int mode = 0; mode < MANGA_MODES; mode++)
			for (int book = 0; book < MANGA_BOOKS; book++)
			{
				int m2 = -1, b2 = -1;
				CHECK_EQ(parseMangaReadingMode(mangaReadingModeId(mode, book), m2, b2), true);
				CHECK_EQ(m2, mode);
				CHECK_EQ(b2, book);	// (a Vertical scroll too: Book keeps the mode chosen)
			}
		// held top-left: the top panel is the reader's left. right to left puts the first page on the right
		CHECK_EQ(!mangaBookEarlierOnTop(MANGA_BOOK_LEFT, true), true);
		CHECK_EQ(mangaBookEarlierOnTop(MANGA_BOOK_LEFT, false), true);
		CHECK_EQ(mangaBookEarlierOnTop(MANGA_BOOK_RIGHT, true), true);
		CHECK_EQ(!mangaBookEarlierOnTop(MANGA_BOOK_RIGHT, false), true);
		CHECK_EQ(mangaBookAngle(MANGA_BOOK_LEFT), 90);
		CHECK_EQ(mangaBookAngle(MANGA_BOOK_RIGHT), 270);
		// top-left: UP points to the reader's left, which is forward in right to left
		CHECK_EQ(mangaBookStep(MANGA_BOOK_LEFT, true, false, -1), 1);
		CHECK_EQ(mangaBookStep(MANGA_BOOK_LEFT, true, false, 1), -1);
		CHECK_EQ(mangaBookStep(MANGA_BOOK_LEFT, false, false, 1), 1);
		// top-right: UP points to the reader's right
		CHECK_EQ(mangaBookStep(MANGA_BOOK_RIGHT, true, false, 1), 1);
		CHECK_EQ(mangaBookStep(MANGA_BOOK_RIGHT, false, false, -1), 1);
		// Swap Left/Right turns it round
		CHECK_EQ(mangaBookStep(MANGA_BOOK_LEFT, true, true, -1), -1);
		CHECK_EQ(mangaBookStep(MANGA_BOOK_LEFT, true, false, 0), 0);
		// a finger moving to the reader's left (up the panel, top-left) turns as the right key: back in right to left
		CHECK_EQ(mangaBookSwipe(MANGA_BOOK_LEFT, true, false, -0.2), -1);
		CHECK_EQ(mangaBookSwipe(MANGA_BOOK_LEFT, false, false, -0.2), 1);
		// top-right: up the panel is the reader's right; a finger going right turns as the left key: forward in rtl
		CHECK_EQ(mangaBookSwipe(MANGA_BOOK_RIGHT, true, false, -0.2), 1);
		CHECK_EQ(mangaBookSwipe(MANGA_BOOK_RIGHT, true, false, 0.0), 0);
	}
	// a title's cover is its own and always the same; the top is dark and the bottom mid
	MangaCoverColors a = mangaCoverColors("Ember Lantern"), b = mangaCoverColors("Ember Lantern");
	CHECK_EQ(a.topR, b.topR);
	CHECK_EQ(a.topG, b.topG);
	CHECK_EQ(a.topB, b.topB);
	CHECK_EQ(a.bottomR, b.bottomR);
	CHECK_EQ(a.bottomG, b.bottomG);
	CHECK_EQ(a.bottomB, b.bottomB);
	std::set<std::tuple<int, int, int>> tops;
	for (int i = 0; i < 40; i++)
	{
		MangaCoverColors c = mangaCoverColors("Series " + std::to_string(i));
		tops.insert({c.topR, c.topG, c.topB});
		CHECK_EQ(c.topR + c.topG + c.topB < c.bottomR + c.bottomG + c.bottomB, true);
	}
	CHECK_EQ(tops.size() > 1, true);	// not every title the same book

	// Resume: the first started-but-unread chapter at its page, else the first unread, else the first
	std::vector<MangaChapterMark> m(3);
	// manga_wait_act: what a waiting Resume / chapter does each pass
	{
		auto act = [](MangaWaitIn in) { return mangaWaitAct(in); };
		MangaWaitIn in;
		in.engineRunning = true; in.haveChapters = true;
		CHECK_EQ((act(in) == MangaWaitAct::Go), true);
		in.checkInFlight = true;
		CHECK_EQ((act(in) == MangaWaitAct::Wait), true);
		in.busyMs = MANGA_ENGINE_USUAL_MS + 1;
		CHECK_EQ((act(in) == MangaWaitAct::TimedOut), true);	// the check hasn't answered 30 s after the engine is up
		in = MangaWaitIn{}; in.engineRunning = true; in.listLoading = true; in.busyMs = MANGA_ENGINE_USUAL_MS + 1;
		CHECK_EQ((act(in) == MangaWaitAct::TimedOut), true);
		in = MangaWaitIn{}; in.busyMs = 120000;	// the engine's own start is never timed out here (it fails by itself)
		CHECK_EQ((act(in) == MangaWaitAct::Wait), true);
		in.checkWanted = true;
		CHECK_EQ((act(in) == MangaWaitAct::SendCheck), true);
		in = MangaWaitIn{}; in.engineRunning = true; in.listFailed = true;
		CHECK_EQ((act(in) == MangaWaitAct::Fail), true);
		in = MangaWaitIn{}; in.engineFailed = true; in.haveChapters = true;
		CHECK_EQ((act(in) == MangaWaitAct::Fail), true);
		in = MangaWaitIn{}; in.engineRunning = true;
		CHECK_EQ((act(in) == MangaWaitAct::Nothing), true);
	}
	// the handheld's sequence (#19): engine starting -> press -> cancel -> press -> engine running -> list -> opens.
	// The page as the Ui keeps it, stepped every pass whichever way the wait began (a picked chapter as a Resume)
	{
		struct Page
		{
			bool waiting = false, engineRunning = false, checkWanted = true, checkInFlight = false, listLoading = false;
			bool haveChapters = true, opened = false;
			int sent = 0;
			int64_t now = 0, busySince = 0;
			void tick()
			{
				if (!waiting) return;
				MangaWaitIn in;
				in.engineRunning = engineRunning;
				in.checkWanted = checkWanted;
				in.checkInFlight = checkInFlight;
				in.listLoading = listLoading;
				in.haveChapters = haveChapters;
				in.busyMs = engineRunning ? now - busySince : 0;
				switch (mangaWaitAct(in))
				{
				case MangaWaitAct::SendCheck: checkWanted = false; checkInFlight = true; sent++; busySince = now; break;
				case MangaWaitAct::Go: waiting = false; opened = true; break;
				case MangaWaitAct::Wait: break;
				default: waiting = false; break;
				}
			}
		} pg;
		pg.waiting = true; pg.tick();	// press: the check goes (queued; it starts the engine)
		CHECK_EQ(pg.sent, 1);
		CHECK_EQ(pg.waiting, true);
		pg.waiting = false; pg.tick();	// cancel: the check stays on its way
		pg.waiting = true; pg.tick();	// press again: not sent twice
		CHECK_EQ(pg.sent, 1);
		pg.now = 28000; pg.engineRunning = true; pg.busySince = pg.now; pg.tick();
		CHECK_EQ(pg.waiting, true);	// the check is still on its way
		pg.now = 29000; pg.checkInFlight = false; pg.listLoading = true; pg.tick();	// answered: the list is asked again
		CHECK_EQ(pg.waiting, true);
		pg.now = 31000; pg.listLoading = false; pg.tick();	// the list arrives
		CHECK_EQ(pg.opened, true);
		CHECK_EQ(pg.waiting, false);
	}
	// manga_open_way: a downloaded chapter never waits for the engine; another waits until it is ready
	CHECK_EQ((mangaOpenWay(false, true) == MangaOpenWay::FromCard), true);
	CHECK_EQ((mangaOpenWay(true, true) == MangaOpenWay::FromCard), true);
	CHECK_EQ((mangaOpenWay(true, false) == MangaOpenWay::FromSource), true);
	CHECK_EQ((mangaOpenWay(false, false) == MangaOpenWay::Wait), true);
	// manga_wait_view: the engine's stage counts the seconds against the usual time, its bar never full
	CHECK_EQ((mangaWaitStage(false, true) == MangaWaitStage::Engine), true);
	CHECK_EQ((mangaWaitStage(true, false) == MangaWaitStage::Series), true);
	CHECK_EQ((mangaWaitStage(true, true) == MangaWaitStage::Chapters), true);
	{
		MangaWaitView v = mangaWaitView(MangaWaitStage::Engine, 12400);
		CHECK_EQ(v.title, std::string("Starting the manga engine\xE2\x80\xA6"));
		CHECK_EQ(v.line, std::string("12 s \xC2\xB7 usually about 30 s"));
		CHECK_EQ(v.share > 0.40 && v.share < 0.42, true);
		v = mangaWaitView(MangaWaitStage::Engine, 41000);
		CHECK_EQ(v.line, std::string("41 s \xC2\xB7 taking longer than usual"));
		CHECK_EQ(v.share, 0.95);
		CHECK_EQ(mangaWaitView(MangaWaitStage::Engine, -5).line, std::string("0 s \xC2\xB7 usually about 30 s"));
		v = mangaWaitView(MangaWaitStage::Series, 9000);
		CHECK_EQ(v.title, std::string("Checking this series\xE2\x80\xA6"));
		CHECK_EQ(v.line.empty() && v.share < 0, true);
		CHECK_EQ(mangaWaitView(MangaWaitStage::Chapters, 0).title, std::string("Getting the chapters\xE2\x80\xA6"));
	}
	// manga_engine_warm: on Home, when the last thing read was an online series lately and nothing plays; once a run
	{
		MangaWarmIn w;
		w.onHome = w.mangaOn = w.engineInstalled = w.lastReadOnline = true;
		w.lastReadAgoS = 3600;
		CHECK_EQ(mangaEngineWarm(w), true);
		MangaWarmIn x = w; x.playing = true; CHECK_EQ(mangaEngineWarm(x), false);	// a video, or a song's visualizer
		x = w; x.onHome = false; CHECK_EQ(mangaEngineWarm(x), false);
		x = w; x.mangaOn = false; CHECK_EQ(mangaEngineWarm(x), false);
		x = w; x.engineInstalled = false; CHECK_EQ(mangaEngineWarm(x), false);	// not installed, or up already
		x = w; x.upgrading = true; CHECK_EQ(mangaEngineWarm(x), false);
		x = w; x.warmedThisRun = true; CHECK_EQ(mangaEngineWarm(x), false);
		x = w; x.lastReadOnline = false; CHECK_EQ(mangaEngineWarm(x), false);	// the card's manga needs no engine
		x = w; x.lastReadAgoS = MANGA_WARM_RECENT_S + 1; CHECK_EQ(mangaEngineWarm(x), false);
		x = w; x.lastReadAgoS = -1; CHECK_EQ(mangaEngineWarm(x), false);
	}
	CHECK_EQ(mangaResume({}).chapter, -1);
	CHECK_EQ(mangaEngineOfferOnEntry(true, false), true);	// the first entry without the engine
	CHECK_EQ(mangaEngineOfferOnEntry(true, true), false);	// said once: after that, Sources > Repositories
	CHECK_EQ(mangaEngineOfferOnEntry(false, false), false);	// installed: nothing to offer
	{
		// ComicInfo's right-to-left: used only while the user has chosen no direction for the series
		CHECK_EQ(mangaOpenMode(MANGA_STRIP, false, true), MANGA_RTL);
		CHECK_EQ(mangaOpenMode(MANGA_LTR, false, true), MANGA_RTL);
		CHECK_EQ(mangaOpenMode(MANGA_LTR, true, true), MANGA_LTR);	// the user's choice wins
		CHECK_EQ(mangaOpenMode(MANGA_STRIP, true, true), MANGA_STRIP);
		CHECK_EQ(mangaOpenMode(MANGA_STRIP, false, false), MANGA_STRIP);	// no word from ComicInfo: the setting
		ComicInfo ci;
		CHECK_EQ(parseComicInfo("<ComicInfo><Manga>YesAndRightToLeft</Manga></ComicInfo>", ci) && ci.rightToLeft, true);
		CHECK_EQ(parseComicInfo("<ComicInfo><Manga>Yes</Manga></ComicInfo>", ci) && !ci.rightToLeft, true);
	}
	{
		// the bulk read marks: the sets and the label's state
		CHECK_EQ(mangaMarkIndices(MangaMarkSet::Previous, 3, 6), (std::vector<int>{0, 1, 2}));
		CHECK_EQ(mangaMarkIndices(MangaMarkSet::Previous, 0, 6).empty(), true);
		CHECK_EQ(mangaMarkIndices(MangaMarkSet::Previous, 9, 4), (std::vector<int>{0, 1, 2, 3}));
		CHECK_EQ(mangaMarkIndices(MangaMarkSet::All, 2, 4), (std::vector<int>{0, 1, 2, 3}));
		std::vector<MangaChapterMark> mk(3);
		CHECK_EQ(mangaAllRead(mk), false);
		for (auto& c : mk) c.read = true;
		CHECK_EQ(mangaAllRead(mk), true);
		mk[1].read = false;
		CHECK_EQ(mangaAllRead(mk), false);
		CHECK_EQ(mangaAllRead({}), false);
	}
	{
		// the series key's words: 8 units a character, "..." cut
		auto w = [](const std::string& t) { return (int)t.size() * 8; };
		auto el = [](const std::string& t, int room) { return t.substr(0, std::max(0, room / 8 - 3)) + "..."; };
		CHECK_EQ(mangaResumeLabel(false, "Ch. 01", 0, 0, 400, w, el), std::string("Start \xC2\xB7 Ch. 01"));
		CHECK_EQ(mangaResumeLabel(true, "Ch. 02", 4, 8, 400, w, el), std::string("Resume \xC2\xB7 Ch. 02 \xC2\xB7 p. 5/8"));
		CHECK_EQ(mangaResumeLabel(true, "Ch. 02", 4, 0, 400, w, el), std::string("Resume \xC2\xB7 Ch. 02 \xC2\xB7 p. 5"));
		std::string cut = mangaResumeLabel(true, "Ch. 2 The very long name of a chapter", 4, 8, 260, w, el);
		CHECK_EQ(cut.find("p. 5/8") != std::string::npos, true);	// the page part always shows
		CHECK_EQ(cut.find("...") != std::string::npos, true);
		CHECK_EQ((int)cut.size() <= 260 / 8, true);
		CHECK_EQ(mangaResumeLabel(true, "Ch. 2 Long", 4, 8, 120, w, el), std::string("Resume \xC2\xB7 p. 5/8"));
		CHECK_EQ(mangaChapterShort("Chapter 12"), std::string("Ch. 12"));
		CHECK_EQ(mangaChapterShort("Prologue"), std::string("Ch. Prologue"));
	}

	m[0].read = true;
	m[1].read = true;
	m[2].read = true;
	CHECK_EQ(mangaResume(m).chapter, 0);
	CHECK_EQ(mangaResume(m).page, 0);

	m[2].read = false;
	CHECK_EQ(mangaResume(m).chapter, 2);
	CHECK_EQ(mangaResume(m).page, 0);

	m[2].page = 6;
	m[2].started = true;
	m[1].read = false;
	// the started one wins over the earlier unread one (a chapter merely unread isn't where you left off)
	CHECK_EQ(mangaResume(m).chapter, 2);
	CHECK_EQ(mangaResume(m).page, 6);

	m[1].started = true;
	m[1].page = 4;
	CHECK_EQ(mangaResume(m).chapter, 1);
	CHECK_EQ(mangaResume(m).page, 4);

	// Sources › Available's search: every word, in the name, the language (its code or its name) or the repository's
	// name; capitals apart; no words is no search
	CHECK_EQ(sourceSearchMatch("", {"MangaDex"}), true);
	CHECK_EQ(sourceSearchMatch("   ", {"MangaDex"}), true);
	CHECK_EQ(sourceSearchMatch("dex", {"MangaDex"}), true);
	CHECK_EQ(sourceSearchMatch("MANGAD", {"MangaDex"}), true);
	CHECK_EQ(sourceSearchMatch("plus", {"MangaDex"}), false);
	CHECK_EQ(sourceSearchMatch("manga  japanese", {"MangaDex", mangaLangName("ja")}), true);
	CHECK_EQ(sourceSearchMatch("manga korean", {"MangaDex", mangaLangName("ja")}), false);
	CHECK_EQ(sourceListed("comics", "", "Public domain comics", "en"), true);
	CHECK_EQ(sourceListed("english", "", "Public domain comics", "en"), true);
	CHECK_EQ(sourceListed("test repo", "", "Public domain comics", "en", "Banana Test Repository"), true);
	// Filter's languages and Search both apply: the words found, yet the language not kept, is not listed
	CHECK_EQ(sourceListed("comics", "en,ja", "Public domain comics", "en"), true);
	CHECK_EQ(sourceListed("comics", "ja", "Public domain comics", "en"), false);
	CHECK_EQ(sourceListed("strips", "en", "Public domain comics", "en"), false);
	CHECK_EQ(sourceListed("comics", "all", "Public domain comics", "multi"), true);	// (a multi-language source is the choice "all")
	CHECK_EQ(mangaLangKept("", "ko"), true);
	CHECK_EQ(mangaLangKept("en", "ko"), false);

	// how old a History row reads
	const int64_t t = 2000000000;	// (big enough that a year before it is still a time)
	CHECK_EQ(mangaAgo(0, t), std::string(""));
	CHECK_EQ(mangaAgo(t + 60, t), std::string(""));
	CHECK_EQ(mangaAgo(t, t), std::string("now"));
	CHECK_EQ(mangaAgo(t - 59, t), std::string("now"));
	CHECK_EQ(mangaAgo(t - 60, t), std::string("1 min ago"));
	CHECK_EQ(mangaAgo(t - 120, t), std::string("2 min ago"));
	CHECK_EQ(mangaAgo(t - 3600, t), std::string("1 h ago"));
	CHECK_EQ(mangaAgo(t - 86400, t), std::string("1 day ago"));
	CHECK_EQ(mangaAgo(t - 2 * 86400, t), std::string("2 days ago"));
	CHECK_EQ(mangaAgo(t - 7 * 86400, t), std::string("1 week ago"));
	CHECK_EQ(mangaAgo(t - 30 * 86400, t), std::string("1 month ago"));
	CHECK_EQ(mangaAgo(t - 365 * 86400, t), std::string("1 year ago"));
	CHECK_EQ(mangaAgo(t - 2 * 365 * 86400, t), std::string("2 years ago"));

	// the item table a source series opened from the Library gets back: its key and title, escaped
	CHECK_EQ(mangaSourceItemJson("abc/12", "A \"quoted\" title"), std::string("{\"key\":\"abc/12\",\"title\":\"A \\\"quoted\\\" title\"}"));
	CHECK_EQ(mangaSourceItemJson("a\\b", "Tab\there"), std::string("{\"key\":\"a\\\\b\",\"title\":\"Tab\\u0009here\"}"));
}

// a source series' page's cache (design 6): the file's name, its JSON round trip and how old a check reads
static void testMangaSeriesCache()
{
	// the name is the digest of the series id, never the id or its URL (a URL has '/' and ':' and can be long)
	const std::string id = "src:repo-hash/source:https://site.example/manga/one?x=1";
	std::string p1 = mangaSeriesCachePath("/state", id);
	CHECK_EQ(p1.rfind("/state/manga/series/", 0), size_t(0));
	CHECK_EQ(p1.compare(p1.size() - 5, 5, ".json"), 0);
	std::string name = p1.substr(p1.rfind('/') + 1);
	CHECK_EQ(name.size(), size_t(64 + 5));
	CHECK_EQ(name.find(':'), std::string::npos);
	CHECK_EQ(name.find("https"), std::string::npos);
	CHECK_EQ(p1, mangaSeriesCachePath("/state", id));
	CHECK_EQ(p1 == mangaSeriesCachePath("/state", id + "2"), false);
	CHECK_EQ(mangaSeriesCachePath("", id), std::string());
	CHECK_EQ(mangaSeriesCachePath("/state", ""), std::string());

	// a round trip through the file
	char tmpl[] = "/tmp/bp-manga-series-cache-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string state = made;

	MangaSeriesCache c;
	c.fetchedAt = 1760000000;
	c.detailsOn = c.chaptersOn = true;
	c.details.title = "Ember \"Lantern\"";
	c.details.author = "Ann";
	c.details.artist = "Bo";
	c.details.description = "Line one\nline two \xE2\x80\x94 \xC3\xBCn\xC3\xAF" "code";
	c.details.status = "ongoing";
	c.details.cover = "https://site.example/c.jpg";
	c.details.genres = {"Action", "Slice of Life"};
	MangaChapter a;
	a.key = "/c/9";
	a.name = "Chapter 9";
	a.group = "Group";
	a.number = 9.5;
	a.date = 1731200000;
	a.json = "{\"key\":\"/c/9\",\"title\":\"Chapter \\\"9\\\"\"}";
	c.chapters.push_back(a);
	MangaChapter b;
	b.key = "12";
	b.name = "Chapter 10";
	b.number = 10;
	b.json = "12";
	c.chapters.push_back(b);

	CHECK_EQ(mangaSeriesCacheWrite(state, id, c), true);
	std::string path = mangaSeriesCachePath(state, id);
	std::ifstream cacheFile(path, std::ios::binary);
	std::string text((std::istreambuf_iterator<char>(cacheFile)), std::istreambuf_iterator<char>());
	cacheFile.close();
	CHECK_EQ(text.empty(), false);
	MangaSeriesCache back;
	CHECK_EQ(mangaSeriesCacheRead(state, id, back), true);
	CHECK_EQ(back.fetchedAt, c.fetchedAt);
	CHECK_EQ(back.detailsOn, true);
	CHECK_EQ(back.chaptersOn, true);
	CHECK_EQ(back.details.title, c.details.title);
	CHECK_EQ(back.details.author, c.details.author);
	CHECK_EQ(back.details.artist, c.details.artist);
	CHECK_EQ(back.details.description, c.details.description);
	CHECK_EQ(back.details.status, c.details.status);
	CHECK_EQ(back.details.cover, c.details.cover);
	CHECK_EQ(back.details.genres.size(), size_t(2));
	CHECK_EQ(back.details.genres[1], std::string("Slice of Life"));
	CHECK_EQ(back.chapters.size(), size_t(2));
	CHECK_EQ(back.chapters[0].key, a.key);
	CHECK_EQ(back.chapters[0].name, a.name);
	CHECK_EQ(back.chapters[0].group, a.group);
	CHECK_EQ(back.chapters[0].number, 9.5);
	CHECK_EQ(back.chapters[0].date, a.date);
	CHECK_EQ(back.chapters[0].json, a.json);
	CHECK_EQ(back.chapters[1].key, b.key);
	CHECK_EQ(back.chapters[1].json, b.json);

	// a missing series is no cache; damaged or other-format text isn't one either (no error to show)
	MangaSeriesCache none;
	CHECK_EQ(mangaSeriesCacheRead(state, id + "x", none), false);
	CHECK_EQ(mangaSeriesCacheParse(text.substr(0, text.size() / 2), none), false);
	CHECK_EQ(mangaSeriesCacheParse(text + "{}", none), false);
	CHECK_EQ(mangaSeriesCacheParse("{\"format\":2}", none), false);
	CHECK_EQ(mangaSeriesCacheWrite("", id, c), false);	// nowhere to keep it

	// how old a check reads, and what counts as stale (6 hours or more: the page offers L2 Refresh)
	const int64_t t = 2000000000;
	CHECK_EQ(mangaCheckedAgo(0, t), std::string(""));
	CHECK_EQ(mangaCheckedAgo(t, t), std::string("today"));
	CHECK_EQ(mangaCheckedAgo(t - 3599, t), std::string("today"));
	CHECK_EQ(mangaCheckedAgo(t - 3600, t), std::string("1 hour"));
	CHECK_EQ(mangaCheckedAgo(t - 6 * 3600, t), std::string("6 hours"));
	CHECK_EQ(mangaCheckedAgo(t - 86399, t), std::string("23 hours"));
	CHECK_EQ(mangaCheckedAgo(t - 86400, t), std::string("1 day"));
	CHECK_EQ(mangaCheckedAgo(t - 2 * 86400, t), std::string("2 days"));
	CHECK_EQ(mangaCheckedAgo(t - 400 * 86400, t), std::string("400 days"));
	CHECK_EQ(mangaCheckedAgo(t + 3600, t), std::string("today"));	// a clock behind the file's stamp
	CHECK_EQ(mangaCheckedStale(0, t), false);
	CHECK_EQ(mangaCheckedStale(t, t), false);
	CHECK_EQ(mangaCheckedStale(t - 6 * 3600 + 1, t), false);
	CHECK_EQ(mangaCheckedStale(t - 6 * 3600, t), true);

	unlink(path.c_str());
	rmdir((state + "/manga/series").c_str());
	rmdir((state + "/manga").c_str());
	rmdir(state.c_str());
}

// the source filters a sheet holds (5.2.1): parsing the source's definitions, defaults, the object search() gets
static void testMangaFilters()
{
	const std::string json =
		"[{\"id\":\"sort\",\"type\":\"sort\",\"name\":\"Sort\",\"options\":[{\"id\":\"popular\",\"name\":\"Popular\"},"
		"{\"id\":\"latest\",\"name\":\"Latest\"}],\"default\":{\"by\":\"latest\",\"asc\":true}},"
		"{\"id\":\"status\",\"type\":\"select\",\"name\":\"Status\",\"options\":[{\"id\":\"any\",\"name\":\"Any\"},"
		"{\"id\":\"ongoing\",\"name\":\"Ongoing\"}],\"default\":\"ongoing\"},"
		"{\"id\":\"only\",\"type\":\"check\",\"name\":\"Only with chapters\",\"default\":true},"
		"{\"id\":\"types\",\"type\":\"multi\",\"name\":\"Type\",\"options\":[{\"id\":\"manga\",\"name\":\"Manga\"},"
		"{\"id\":\"manhwa\",\"name\":\"Manhwa\"}],\"default\":[\"manga\"]},"
		"{\"id\":\"genres\",\"type\":\"tri\",\"name\":\"Genres\",\"options\":[{\"id\":\"action\",\"name\":\"Action\"},"
		"{\"id\":\"romance\",\"name\":\"Romance\"}],\"default\":{\"include\":[\"romance\"]}},"
		"{\"id\":\"author\",\"type\":\"text\",\"name\":\"Author\",\"default\":\"Ann\"},"
		"{\"id\":\"plain\",\"type\":\"sort\",\"name\":\"Plain\",\"options\":[{\"id\":\"name\",\"name\":\"Name\"},"
		"{\"id\":\"date\",\"name\":\"Date\"}]},"
		"{\"id\":\"tags\",\"type\":\"group\",\"name\":\"Tags\",\"filters\":[{\"id\":\"theme\",\"type\":\"tri\","
		"\"name\":\"Themes\",\"options\":[{\"id\":\"isekai\",\"name\":\"Isekai\"}]}]}]";

	std::vector<MangaFilter> defs;
	std::string error;
	CHECK_EQ(mangaFiltersParse(json, defs, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(defs.size(), (size_t)8);
	CHECK_EQ(defs[0].name, std::string("Sort"));
	CHECK_EQ(defs[7].children.size(), (size_t)1);

	std::vector<MangaFilterValue> vals = mangaFilterDefaults(defs);
	CHECK_EQ(vals[0].sortBy, std::string("latest"));
	CHECK_EQ(vals[0].sortAsc, true);
	CHECK_EQ(vals[1].select, std::string("ongoing"));
	CHECK_EQ(vals[2].check, true);
	CHECK_EQ(vals[3].multi.size(), (size_t)2);
	CHECK_EQ(vals[3].multi[0], 1);
	CHECK_EQ(vals[3].multi[1], 0);
	CHECK_EQ(vals[4].tri[0], 0);
	CHECK_EQ(vals[4].tri[1], 1);
	CHECK_EQ(vals[5].text, std::string("Ann"));
	// a sort that declares no direction starts descending, and takes its first option
	CHECK_EQ(vals[6].sortBy, std::string("name"));
	CHECK_EQ(vals[6].sortAsc, false);
	CHECK_EQ(vals[7].children.size(), (size_t)1);
	CHECK_EQ(vals[7].children[0].tri.size(), (size_t)1);

	// the chosen values become exactly the object 5.2.1 gives search(): ids, {by, asc}, bools, include/exclude
	vals[0].sortBy = "popular";
	vals[0].sortAsc = false;
	vals[1].select = "any";
	vals[2].check = false;
	vals[3].multi[0] = 0;
	vals[3].multi[1] = 1;
	vals[4].tri[0] = 1;
	vals[4].tri[1] = 2;
	vals[5].text = " Bob ";
	vals[7].children[0].tri[0] = 1;
	CHECK_EQ(mangaFilterValuesJson(defs, vals),
		std::string("{\"sort\":{\"by\":\"popular\",\"asc\":false},\"status\":\"any\",\"only\":false,"
			"\"types\":[\"manhwa\"],\"genres\":{\"include\":[\"action\"],\"exclude\":[\"romance\"]},"
			"\"author\":\"Bob\",\"plain\":{\"by\":\"name\",\"asc\":false},"
			"\"tags\":{\"theme\":{\"include\":[\"isekai\"],\"exclude\":[]}}}"));

	// a row's summary: the option's name, On/Off, the ticks, and a group's children counted
	CHECK_EQ(mangaFilterSummary(defs[0], vals[0]), std::string("Popular"));
	CHECK_EQ(mangaFilterSummary(defs[1], vals[1]), std::string("Any"));
	CHECK_EQ(mangaFilterSummary(defs[2], vals[2]), std::string("Off"));
	CHECK_EQ(mangaFilterSummary(defs[3], vals[3]), std::string("\xE2\x9C\x93" "1"));
	CHECK_EQ(mangaFilterSummary(defs[4], vals[4]), std::string("\xE2\x9C\x93" "1 \xE2\x9C\x97" "1"));
	CHECK_EQ(mangaFilterSummary(defs[5], vals[5]), std::string("Bob"));
	CHECK_EQ(mangaFilterSummary(defs[7], vals[7]), std::string("\xE2\x9C\x93" "1"));

	// a filter or option the source no longer lists falls back to its default; the list lengths fit again
	vals[1].select = "gone";
	vals[0].sortBy = "gone";
	vals[3].multi.resize(1, 0);
	vals[4].tri.resize(3, 0);
	mangaFilterFit(defs, vals);
	CHECK_EQ(vals[1].select, std::string("ongoing"));
	CHECK_EQ(vals[0].sortBy, std::string("latest"));
	CHECK_EQ(vals[3].multi.size(), (size_t)2);
	CHECK_EQ(vals[4].tri.size(), (size_t)2);

	// a malformed list is an error; unknown or empty definitions are dropped quietly
	std::vector<MangaFilter> bad;
	CHECK_EQ(mangaFiltersParse("not json", bad, error), false);
	CHECK_EQ(error.empty(), false);
	std::vector<MangaFilter> odd;
	CHECK_EQ(mangaFiltersParse("[{\"id\":\"x\",\"type\":\"nope\"},{\"id\":\"\",\"type\":\"text\"},"
		"{\"type\":\"text\"},{\"id\":\"y\",\"type\":\"text\"}]", odd, error), true);
	CHECK_EQ(odd.size(), (size_t)1);
	CHECK_EQ(odd[0].id, std::string("y"));
	CHECK_EQ(mangaFiltersParse("[]", odd, error), true);
	CHECK_EQ(odd.size(), (size_t)0);
}

// the left stick's speed curve (issue 16): a dead zone round the middle, then squared, up to a panel's height a second
// lay::Scroller (scroller.h): a list that follows the finger, glides, bands at its ends and keeps the cursor in view
// the text reader's lift (lay::Flick): a drag at a reading pace stops where it lifts; only a deliberate flick glides
static void testTextFlick()
{
	using lay::Flick;
	auto drag = [](double speed, int64_t restMs) {
		Flick f;
		f.press(400, 0);
		double y = 400;
		for (int64_t t = 8; t <= 200; t += 8)
		{
			y -= speed * 8;
			f.move(y, t);
		}
		return f.lift(200 + restMs);
	};
	CHECK_EQ(drag(0.4, 0), 0.0);	// an ordinary drag (0.4 units a ms): stops at the lift
	CHECK_EQ(drag(0.85, 0), 0.0);	// just under the threshold
	double v = drag(2.0, 0);	// a flick, finger going up: the text glides on, at the gain's share
	CHECK_EQ(v > 1.59 && v < 1.61, true);
	CHECK_EQ(drag(-2.0, 0) < -1.59, true);	// and the other way
	CHECK_EQ(drag(2.0, 60), 0.0);	// a flick that rested before the lift: none
	CHECK_EQ(drag(50, 0) <= lay::Scroller::MAX_SPEED * Flick::GAIN + 1e-9, true);	// capped
	Flick tap;
	tap.press(300, 0);
	CHECK_EQ(tap.lift(50), 0.0);	// no moves at all
}

static void testScroller()
{
	using lay::Scroller;
	auto fresh = [] {
		Scroller s;
		s.setExtent(3000, 300);	// 50 rows of 60 in a view of 300: offsets 0..2700
		return s;
	};
	// a tap: the finger's drift under the slop moves nothing, and the lift starts nothing
	{
		Scroller s = fresh();
		CHECK_EQ(s.press(200, 0), false);
		CHECK_EQ(s.move(205, 16), false);
		CHECK_EQ(s.offset(), 0.0);
		s.release(32);
		CHECK_EQ(s.moving(), false);
	}
	// pull to refresh: only a list with it, only past the top, only beyond PULL_REFRESH; the lift then rests the
	// refresh's row (REFRESH_ROW) over the top until unhold(); a short pull springs back and refreshes nothing
	{
		Scroller s = fresh();
		s.setPull(true);
		s.press(100, 0);
		s.move(110, 10);
		s.move(160, 40);	// 50 of finger: the band shows less than that
		CHECK_EQ(s.pulled() > 0, true);
		CHECK_EQ(s.pulled() < Scroller::PULL_REFRESH, true);
		CHECK_EQ(s.armed(), false);
		CHECK_EQ(s.release(200), false);
		for (int t = 200; t < 2000 && s.step(t); t += 16) {}
		CHECK_EQ(s.offset(), 0.0);
		CHECK_EQ(s.holding(), false);
	}
	{
		Scroller s = fresh();
		s.setPull(true);
		s.press(100, 0);
		s.move(110, 10);
		s.move(330, 300);	// far down: past the threshold
		CHECK_EQ(s.pulled() >= Scroller::PULL_REFRESH, true);
		CHECK_EQ(s.armed(), true);
		CHECK_EQ(s.release(1000), true);
		CHECK_EQ(s.holding(), true);
		for (int t = 1000; t < 3000 && s.step(t); t += 16) {}
		CHECK_EQ(std::fabs(s.offset() + Scroller::REFRESH_ROW) < 0.5, true);	// resting with the row showing
		s.setExtent(3000, 300);	// (a draw meanwhile keeps it there)
		CHECK_EQ(std::fabs(s.offset() + Scroller::REFRESH_ROW) < 0.5, true);
		s.unhold(3000);
		for (int t = 3000; t < 5000 && s.step(t); t += 16) {}
		CHECK_EQ(s.offset(), 0.0);
		CHECK_EQ(s.holding(), false);
	}
	{
		// the same pull on a list without it, or from the bottom end: no refresh
		Scroller s = fresh();
		s.press(100, 0);
		s.move(110, 10);
		s.move(330, 300);
		CHECK_EQ(s.armed(), false);
		CHECK_EQ(s.release(1000), false);
		Scroller e = fresh();
		e.setPull(true);
		e.jump(2700);
		e.press(330, 0);
		e.move(320, 10);
		e.move(100, 300);	// past the end, upward
		CHECK_EQ(e.armed(), false);
		CHECK_EQ(e.release(1000), false);
		// a list in the middle pulled down only as far as its top: not past it, no refresh
		Scroller m = fresh();
		m.setPull(true);
		m.jump(300);
		m.press(100, 0);
		m.move(110, 10);
		m.move(400, 300);	// 290 down from 300: still 10 short of the top
		CHECK_EQ(m.armed(), false);
		CHECK_EQ(m.release(1000), false);
	}
	// a drag follows the finger unit for unit (fractions kept), from where it passed the slop: no jump
	{
		Scroller s = fresh();
		s.jump(500);
		s.press(300, 0);
		CHECK_EQ(s.move(290, 10), true);	// past the slop: the drag starts here
		CHECK_EQ(s.offset(), 500.0);
		s.move(250.5, 20);
		CHECK_EQ(s.offset(), 539.5);
		s.move(260.5, 30);
		CHECK_EQ(s.offset(), 529.5);
		CHECK_EQ(s.dragging(), true);
	}
	// a flick glides on in its direction, slows, and stops by itself; a 5 ms and a 50 ms stepper agree
	{
		Scroller a = fresh(), b = fresh();
		for (Scroller* s : {&a, &b})
		{
			s->jump(1000);
			s->press(400, 0);
			for (int i = 1; i <= 10; i++) s->move(400 - 15.0 * i, 10 * i);	// 1.5 units a ms, upward: down the list
			s->release(100);
		}
		CHECK_EQ(a.moving(), true);
		CHECK_EQ(a.speed() > 1.4 && a.speed() < 1.6, true);
		double before = a.offset();
		for (int t = 105; t <= 400; t += 5) a.step(t);
		for (int t = 150; t <= 400; t += 50) b.step(t);
		CHECK_EQ(a.offset() > before + 200, true);
		CHECK_EQ(std::fabs(a.offset() - b.offset()) < 0.01, true);
		for (int t = 400; t < 5000; t += 16) a.step(t);
		CHECK_EQ(a.moving(), false);
		// it went about speed x tau further than the lift, and stopped inside the list
		CHECK_EQ(a.offset() > before + 400 && a.offset() < before + 500, true);
	}
	// a finger that rested before its lift leaves the list where it is
	{
		Scroller s = fresh();
		s.jump(1000);
		s.press(400, 0);
		for (int i = 1; i <= 5; i++) s.move(400 - 20.0 * i, 10 * i);
		s.release(250);	// still for 200 ms
		CHECK_EQ(s.moving(), false);
	}
	// a touch on a gliding list catches it: it stops there, and that touch is no tap
	{
		Scroller s = fresh();
		s.jump(1000);
		s.press(400, 0);
		for (int i = 1; i <= 10; i++) s.move(400 - 20.0 * i, 10 * i);
		s.release(100);
		s.step(150);
		double at = s.offset();
		CHECK_EQ(s.press(200, 150), true);
		CHECK_EQ(s.moving(), false);
		CHECK_EQ(s.offset(), at);
		s.release(160);
		CHECK_EQ(s.moving(), false);
	}
	// pulled past the top: the content gives less than the finger (a rubber band), then springs back to 0 and stays
	{
		Scroller s = fresh();
		s.press(100, 0);
		s.move(120, 10);
		s.move(220, 500);	// 100 past the top, slowly
		CHECK_EQ(s.offset() < -30 && s.offset() > -100, true);
		s.release(1000);
		CHECK_EQ(s.moving(), true);
		bool under = true;
		for (int t = 1000; t < 3000; t += 16)
		{
			s.step(t);
			if (s.offset() > 0.001) under = false;
		}
		CHECK_EQ(under, true);	// back without passing the end
		CHECK_EQ(s.offset(), 0.0);
		CHECK_EQ(s.moving(), false);
	}
	// a glide that meets the end runs on a little past it, then settles exactly on it
	{
		Scroller s = fresh();
		s.jump(2500);
		s.press(400, 0);
		for (int i = 1; i <= 10; i++) s.move(400 - 30.0 * i, 10 * i);	// 3 units a ms
		s.release(100);
		double most = 0;
		for (int t = 100; t < 4000; t += 16)
		{
			s.step(t);
			most = std::max(most, s.offset());
		}
		CHECK_EQ(most > 2700 && most < 2700 + 80, true);
		CHECK_EQ(s.offset(), 2700.0);
		CHECK_EQ(s.moving(), false);
	}
	// the cursor kept in view: a row below the view glides up into it, a row in view moves nothing
	{
		Scroller s = fresh();
		s.reveal(120, 60, 0);
		CHECK_EQ(s.moving(), false);
		s.reveal(400, 60, 0);	// rows 400..460 in a 300 view: offset 160
		CHECK_EQ(s.moving(), true);
		for (int t = 0; t < 2000; t += 16) s.step(t);
		CHECK_EQ(s.offset(), 160.0);
		// keys held: each step adds to the glide's target, not to where it is now
		s.reveal(460, 60, 2000);
		s.step(2016);
		s.reveal(520, 60, 2016);
		for (int t = 2016; t < 4000; t += 16) s.step(t);
		CHECK_EQ(s.offset(), 280.0);
		// up past the top of the view
		s.reveal(60, 60, 4000);
		for (int t = 4000; t < 6000; t += 16) s.step(t);
		CHECK_EQ(s.offset(), 60.0);
	}
	// the rows under a finger with the list at a pixel offset; outside the view or past the last: none
	{
		Scroller s = fresh();
		s.jump(30);
		CHECK_EQ(s.rowAt(100, 100, 300, 60, 50), 0);
		CHECK_EQ(s.rowAt(135, 100, 300, 60, 50), 1);
		CHECK_EQ(s.rowAt(99, 100, 300, 60, 50), -1);
		CHECK_EQ(s.rowAt(400, 100, 300, 60, 50), -1);
		CHECK_EQ(s.rowAt(390, 100, 300, 60, 5), -1);	// row 6 of 5
		CHECK_EQ(s.firstRow(60), 0);
		CHECK_EQ(s.rowsTouched(60, 50), 6);	// 30..330: rows 0 to 5
		s.jump(60);
		CHECK_EQ(s.rowsTouched(60, 50), 5);
	}
	// a list that came back shorter is at its new end; one that fits can't scroll
	{
		Scroller s = fresh();
		s.jump(2700);
		s.setExtent(600, 300);
		CHECK_EQ(s.offset(), 300.0);
		s.setExtent(200, 300);
		CHECK_EQ(s.offset(), 0.0);
		s.press(100, 0);
		s.move(50, 10);
		s.move(0, 20);
		CHECK_EQ(s.offset() > 0, true);	// (the band, either way)
		s.release(1000);
		for (int t = 1000; t < 3000; t += 16) s.step(t);
		CHECK_EQ(s.offset(), 0.0);
	}
}

// LruCache (lrucache.h): the text cache's eviction, the least recently used first, each one dropped through its deleter
static void testLruCache()
{
	std::vector<int> dropped;
	LruCache<int> c(3, [&](int v) { dropped.push_back(v); });
	c.put("a", 1);
	c.put("b", 2);
	c.put("c", 3);
	CHECK_EQ(*c.find("a"), 1);	// a used: b is now the oldest
	c.put("d", 4);
	CHECK_EQ(dropped, std::vector<int>{2});
	CHECK_EQ(c.find("b") == nullptr, true);
	CHECK_EQ(c.size(), (size_t)3);
	c.put("a", 5);	// a replaced: the old value is dropped
	CHECK_EQ(dropped, (std::vector<int>{2, 1}));
	CHECK_EQ(*c.find("a"), 5);
	c.eraseIf([](const std::string& k) { return k == "c"; });
	CHECK_EQ(dropped, (std::vector<int>{2, 1, 3}));
	c.clear();
	CHECK_EQ(c.size(), (size_t)0);
	CHECK_EQ(dropped.size(), (size_t)5);
}

static void testStickScroll()
{
	auto near = [](double a, double b, double eps = 0.001) { return std::fabs(a - b) <= eps; };
	const double panel = 480;
	// a resting stick and its drift do nothing
	CHECK_EQ(stickScrollSpeed(0, panel), 0.0);
	CHECK_EQ(stickScrollSpeed((int)(0.10 * 32767), panel), 0.0);
	CHECK_EQ(stickScrollSpeed(-(int)(0.14 * 32767), panel), 0.0);
	CHECK_EQ(stickScrollSpeed(-5043, panel), 0.0);	// an RG DS Plus's left stick at rest (15.4% up)
	CHECK_EQ(stickScrollSpeed((int)(STICK_DEAD_ZONE * 32767), panel), 0.0);
	// just past it, a crawl (the curve is gentle at first); half a push, still well under half speed
	double edge = stickScrollSpeed((int)((STICK_DEAD_ZONE + 0.01) * 32767), panel);
	CHECK_EQ(edge > 0 && edge < 4, true);
	double half = stickScrollSpeed((int)(0.50 * 32767), panel);
	CHECK_EQ(half > 0 && half < panel * 0.25, true);
	// a full push either way is the panel a second, and the sign follows the axis (up negative)
	CHECK_EQ(near(stickScrollSpeed(32767, panel), panel), true);
	CHECK_EQ(near(stickScrollSpeed(-32768, panel), -panel), true);
	CHECK_EQ(stickScrollSpeed(-32768, panel) < 0, true);
	// every push past the dead zone is faster than the one before it
	CHECK_EQ(stickScrollSpeed((int)(0.30 * 32767), panel) < stickScrollSpeed((int)(0.60 * 32767), panel), true);
	// a bad speed or dead zone doesn't move anything
	CHECK_EQ(stickScrollSpeed(32767, 0), 0.0);
	CHECK_EQ(stickScrollSpeed(32767, -480), 0.0);
	CHECK_EQ(stickScrollSpeed(32767, 480, 1.0), 0.0);
}

// the volume keys' step (the player's D-pad UP / DOWN): five a press, and a hold that stops at 100% (only a fresh
// press boosts past it, up to Max volume)
static void testVolumeStep()
{
	// under the handheld's 100%: five either way, a hold or a press
	CHECK_EQ(volumeStep(90, 120, true, false).v, 95);
	CHECK_EQ(volumeStep(90, 120, true, true).v, 95);
	CHECK_EQ(volumeStep(97, 120, true, true).v, 100);
	CHECK_EQ(volumeStep(100, 120, false, false).v, 95);
	CHECK_EQ(volumeStep(100, 120, false, true).v, 95);
	CHECK_EQ(volumeStep(3, 120, false, false).v, 0);
	CHECK_EQ(volumeStep(0, 120, false, true).v, 0);
	// a hold at 100% stops there (and says so once); a fresh press goes on, five at a time, to Max volume
	auto held = volumeStep(100, 120, true, true);
	CHECK_EQ(held.v, 100);
	CHECK_EQ(held.stopped, true);
	CHECK_EQ(volumeStep(100, 120, true, false).v, 105);
	CHECK_EQ(volumeStep(105, 120, true, false).v, 110);
	CHECK_EQ(volumeStep(115, 120, true, false).v, 120);
	CHECK_EQ(volumeStep(120, 120, true, false).v, 120);
	// a hold can't add beyond a fresh press's boost either
	CHECK_EQ(volumeStep(105, 120, true, true).v, 105);
	CHECK_EQ(volumeStep(105, 120, true, true).stopped, false);
	// down takes the gain off first, then the handheld's volume
	CHECK_EQ(volumeStep(120, 120, false, false).v, 115);
	CHECK_EQ(volumeStep(105, 120, false, true).v, 100);
	CHECK_EQ(volumeStep(100, 120, false, false).v, 95);
	// Max volume 100%: 100 is the top, no gain (a hold there is the top, not a boost stopped)
	CHECK_EQ(volumeStep(95, 100, true, false).v, 100);
	CHECK_EQ(volumeStep(100, 100, true, false).v, 100);
	auto atTop = volumeStep(100, 100, true, true);
	CHECK_EQ(atTop.v, 100);
	CHECK_EQ(atTop.stopped, true);
	// Max volume 150%
	CHECK_EQ(volumeStep(145, 150, true, false).v, 150);
	CHECK_EQ(volumeStep(150, 150, true, true).v, 150);
	// a nonsense level is clamped to the range, never under it or over Max volume
	CHECK_EQ(volumeStep(-1, 120, true, false).v, 5);
	CHECK_EQ(volumeStep(500, 120, false, false).v, 115);
}

// the paged modes: rows of centred pages, drag and snap, and Right/Left through tall pages
static void testPaged()
{
	// the file's own near(): the global one is declared past this point
	auto near = [](double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; };
	auto find = [](const std::vector<Paged::Placement>& v, int page)
	{
		for (auto& q : v) if (q.page == page) return q;
		return Paged::Placement{page, 0, 0, 0, 0};	// w == 0: the page isn't in the view
	};

	// layout: the placeholder 1.5 fills this 4:3 view at fit Page, and at rest only that page is in the view
	Paged p;
	p.setView(400, 600);
	p.setPages(4);
	CHECK_EQ(p.pageCount(), 4);
	CHECK_EQ(p.current(), 0);
	CHECK_EQ(p.moving(), false);
	auto pl = p.placements();
	CHECK_EQ(pl.size(), (size_t)1);
	CHECK_EQ(near(pl[0].x, 0), true);
	CHECK_EQ(near(pl[0].y, 0), true);
	CHECK_EQ(near(pl[0].w, 400), true);
	CHECK_EQ(near(pl[0].h, 600), true);
	CHECK_EQ(p.vscroll(), 0.0);

	// a page smaller than the view is centred: x when fit Page narrows it, y when it is short
	Paged narrow;
	narrow.setView(400, 600);
	narrow.setPages(2, 3.0);	// drawn 200 x 600: the equal neighbour touches the view's edge, so two are in it
	pl = narrow.placements();
	CHECK_EQ(pl.size(), (size_t)2);
	CHECK_EQ(near(find(pl, 0).x, 100), true);
	CHECK_EQ(near(find(pl, 0).w, 200), true);
	CHECK_EQ(near(find(pl, 0).y, 0), true);
	Paged low;
	low.setView(400, 600);
	low.setPages(2, 0.5);	// drawn 400 x 200
	pl = low.placements();
	CHECK_EQ(pl.size(), (size_t)1);
	CHECK_EQ(near(find(pl, 0).y, 200), true);
	CHECK_EQ(near(find(pl, 0).h, 200), true);

	// an ltr drag moves the row 1:1 (a finger right walks back along the row), x goes negative, current is the
	// page the row's middle is nearest to
	p.goTo(1, 0, false);
	CHECK_EQ(p.current(), 1);
	p.touchDown(0);
	p.drag(150, 0, 50);
	pl = p.placements();
	CHECK_EQ(pl.size(), (size_t)2);
	CHECK_EQ(near(find(pl, 0).x, -250), true);
	CHECK_EQ(near(find(pl, 1).x, 150), true);
	CHECK_EQ(p.current(), 1);	// 150 of the 400 back: nearer page 1's centre than page 0's
	// a short slow release snaps back over 220 ms with an ease-out cubic
	p.release(200);
	CHECK_EQ(p.moving(), true);
	CHECK_EQ(p.step(310), true);	// half way: 0.875 of 150 px travelled
	CHECK_EQ(near(find(p.placements(), 1).x, 18.75), true);
	CHECK_EQ(p.step(420), false);
	CHECK_EQ(p.current(), 1);
	CHECK_EQ(near(find(p.placements(), 1).x, 0), true);
	// a slow drag is enough once the row is past the middle
	p.touchDown(500);
	p.drag(250, 0, 800);	// 150 along the row: page 0's centre is the nearer one
	p.release(1100);	// the finger rested: no velocity in the last 100 ms, and none is needed
	CHECK_EQ(p.moving(), true);
	CHECK_EQ(p.step(1320), false);
	CHECK_EQ(p.current(), 0);

	// a fast flick turns however short the drag, in each direction; 400 px/s is not over 400
	Paged f;
	f.setView(400, 600);
	f.setPages(5);
	f.goTo(2, 0, false);	// the row's middle 800 along, page 2's centre
	f.touchDown(0);
	f.drag(-80, 0, 20);	// a finger left: ltr forward, 800 px/s over the last 20 ms
	f.drag(-80, 0, 40);
	CHECK_EQ(near(find(f.placements(), 2).x, 0), false);	// the row is 160 px on, page 3 peeking in
	f.release(40);
	CHECK_EQ(f.moving(), true);
	CHECK_EQ(f.step(260), false);	// the snap's 220 ms
	CHECK_EQ(f.current(), 3);
	CHECK_EQ(near(find(f.placements(), 3).x, 0), true);
	f.touchDown(300);
	f.drag(80, 0, 320);	// and the way back
	f.drag(80, 0, 340);
	f.release(340);
	CHECK_EQ(f.moving(), true);
	CHECK_EQ(f.step(560), false);
	CHECK_EQ(f.current(), 2);
	f.touchDown(600);
	f.drag(8, 0, 620);	// exactly 400 px/s: no flick, and the drag is nowhere near half a page
	f.drag(8, 0, 640);
	f.release(640);
	CHECK_EQ(f.moving(), true);	// it still glides back to the nearest page
	CHECK_EQ(f.step(860), false);
	CHECK_EQ(f.current(), 2);
	// a row held at an end stops its samples moving there, so no flick turns past the first page or the last
	f.goTo(0, 900, false);
	f.touchDown(1000);
	f.drag(150, 0, 1020);	// ltr back at the chapter's start: the row cannot go before page 0
	f.drag(150, 0, 1040);
	f.release(1040);
	CHECK_EQ(f.moving(), false);
	CHECK_EQ(f.current(), 0);
	f.goTo(4, 1100, false);
	f.touchDown(1200);
	f.drag(-150, 0, 1220);	// ltr forward at the chapter's end
	f.drag(-150, 0, 1240);
	f.release(1240);
	CHECK_EQ(f.moving(), false);
	CHECK_EQ(f.current(), 4);
	CHECK_EQ(f.atEnd(), true);
	f.forward(1300);	// nothing left: at rest, no animation
	CHECK_EQ(f.moving(), false);

	// right to left: the row runs the other way about the centred page; a finger right is toward the next page
	Paged r;
	r.setView(400, 600);
	r.setPages(4);
	r.setRtl(true);
	r.goTo(1, 0, false);
	CHECK_EQ(r.placements().size(), (size_t)1);	// the shown page is centred either way
	CHECK_EQ(near(find(r.placements(), 1).x, 0), true);
	r.touchDown(0);
	r.drag(150, 0, 50);	// next page 2 enters from the left as the row slides right
	pl = r.placements();
	CHECK_EQ(pl.size(), (size_t)2);
	CHECK_EQ(near(find(pl, 1).x, 150), true);
	CHECK_EQ(near(find(pl, 2).x, -250), true);
	CHECK_EQ(r.current(), 1);
	r.release(200);	// short and slow: back to 1
	CHECK_EQ(r.moving(), true);
	CHECK_EQ(r.step(420), false);
	CHECK_EQ(r.current(), 1);
	r.touchDown(500);
	r.drag(80, 0, 520);	// a right flick: forward, one page
	r.drag(80, 0, 540);
	r.release(540);
	CHECK_EQ(r.moving(), true);
	CHECK_EQ(r.step(760), false);
	CHECK_EQ(r.current(), 2);
	CHECK_EQ(near(find(r.placements(), 2).x, 0), true);
	r.touchDown(800);
	r.drag(-80, 0, 820);	// and back with a left one
	r.drag(-80, 0, 840);
	r.release(840);
	CHECK_EQ(r.step(1060), false);
	CHECK_EQ(r.current(), 1);
	r.goTo(0, 1100, false);
	r.touchDown(1200);
	r.drag(-150, 0, 1220);	// rtl back at the chapter's start: nothing turns past it
	r.drag(-150, 0, 1240);
	r.release(1240);
	CHECK_EQ(r.moving(), false);
	CHECK_EQ(r.current(), 0);
	// a page that fits the view has nothing to pan: a vertical drag does nothing
	r.touchDown(1300);
	r.drag(0, -100, 1320);
	CHECK_EQ(r.vscroll(), 0.0);
	r.release(1340);
	CHECK_EQ(r.moving(), false);

	// the stick's sideways pan (LEFTX): a page wider than the view pans, stopped at its edges; a fitting one stays
	{
		Paged sx;
		sx.setView(400, 600);
		sx.setPages(3, 0.6);
		sx.setFit(Paged::FitFill);	// 1000 wide: 600 over sideways
		CHECK_EQ(sx.canPanH(), true);
		CHECK_EQ(sx.panBy(0, 80), true);
		CHECK_EQ(near(sx.hscroll(), 80), true);
		CHECK_EQ(sx.panBy(0, 1000), true);
		CHECK_EQ(near(sx.hscroll(), 600), true);
		CHECK_EQ(sx.panBy(0, 10), false);
		CHECK_EQ(sx.panBy(0, -1000), true);
		CHECK_EQ(sx.hscroll(), 0.0);
		sx.setRtl(true);	// the offset runs with the reading order: right is back
		sx.panBy(0, -50);
		CHECK_EQ(near(sx.hscroll(), 50), true);
		Paged fit;
		fit.setView(400, 600);
		fit.setPages(3, 1.5);
		fit.setFit(Paged::FitWidth);
		CHECK_EQ(fit.canPanH(), false);
		CHECK_EQ(fit.panBy(0, 50), false);
		// the Strip's column the same once zoomed wider than the view (its fit has nothing across)
		Strip st;
		st.setView(400, 600);
		st.setPages(3, 1.5);
		CHECK_EQ(st.canPan(), false);
		CHECK_EQ(st.panBy(50), false);
		st.setZoom(2.0, 0, 0);	// 800 wide: 400 over
		CHECK_EQ(st.canPan(), true);
		CHECK_EQ(st.panBy(80), true);
		CHECK_EQ(near(st.pan(), 80), true);
		CHECK_EQ(st.panBy(1000), true);
		CHECK_EQ(near(st.pan(), 400), true);
		CHECK_EQ(st.panBy(10), false);
		CHECK_EQ(st.panBy(-1000), true);
		CHECK_EQ(st.pan(), 0.0);
	}
	// a tall page at fit Width scrolls inside before it turns, and Right opens the next page at the top
	Paged t;
	t.setView(400, 600);
	t.setPages(3, 1.5);
	t.setFit(Paged::FitWidth);
	t.setPageSize(1, 400, 900);	// page 1: 300 px over the view's bottom
	t.goTo(1, 0, false);
	pl = t.placements();
	CHECK_EQ(pl.size(), (size_t)1);
	CHECK_EQ(near(find(pl, 1).h, 900), true);
	CHECK_EQ(near(find(pl, 1).y, 0), true);
	CHECK_EQ(t.vscroll(), 0.0);
	// the left stick's pan (issue 16): down and up inside a page taller than the view, stopped at its edges
	CHECK_EQ(t.canPanV(), true);
	CHECK_EQ(t.panBy(60), true);
	CHECK_EQ(near(t.vscroll(), 60), true);
	CHECK_EQ(t.panBy(-1000), true);
	CHECK_EQ(t.vscroll(), 0.0);
	CHECK_EQ(t.panBy(-10), false);
	CHECK_EQ(t.panBy(1000), true);
	CHECK_EQ(near(t.vscroll(), 300), true);
	CHECK_EQ(t.panBy(10), false);
	t.panBy(-1000);	// (back to the top for the steps below)
	CHECK_EQ(r.canPanV(), false);	// a page that fits the view: the stick leaves it alone
	CHECK_EQ(r.panBy(10), false);
	t.forward(0);	// one screenful (540), which here is the rest of the page
	CHECK_EQ(t.moving(), true);
	CHECK_EQ(t.step(180), false);	// the D-pad step slides for 180 ms
	CHECK_EQ(t.current(), 1);	// a screenful never turns the page
	CHECK_EQ(near(t.vscroll(), 300), true);
	CHECK_EQ(near(find(t.placements(), 1).y, -300), true);	// its bottom at the view's
	t.forward(200);	// at its end: the next page, opened at the top
	CHECK_EQ(t.step(380), false);
	CHECK_EQ(t.current(), 2);
	CHECK_EQ(t.vscroll(), 0.0);
	CHECK_EQ(t.atEnd(), true);	// the last page, all of it shown
	t.forward(400);
	CHECK_EQ(t.moving(), false);
	t.back(500);	// Left back over the turn opens the previous page at its end
	CHECK_EQ(t.step(680), false);
	CHECK_EQ(t.current(), 1);
	CHECK_EQ(near(t.vscroll(), 300), true);
	t.nextPage(700);	// R skips the rest of a tall page and goes straight on
	CHECK_EQ(t.step(880), false);
	CHECK_EQ(t.current(), 2);
	CHECK_EQ(t.vscroll(), 0.0);
	t.back(900);	// and Left lands there from the next page's top
	t.step(1080);
	CHECK_EQ(near(t.vscroll(), 300), true);
	t.back(1200);	// a screenful up inside it
	CHECK_EQ(t.step(1380), false);
	CHECK_EQ(near(t.vscroll(), 0), true);
	CHECK_EQ(t.current(), 1);
	t.back(1500);	// at its top: the previous page
	CHECK_EQ(t.step(1680), false);
	CHECK_EQ(t.current(), 0);
	t.prevPage(1700);	// L at the chapter's start: nothing
	CHECK_EQ(t.moving(), false);
	CHECK_EQ(t.current(), 0);

	// a vertical drag snaps the scroll to a screenful's bounds, a fast one goes one further
	Paged v2;
	v2.setView(400, 600);
	v2.setPages(3, 1.5);
	v2.setFit(Paged::FitWidth);
	v2.setPageSize(1, 400, 900);	// bounds: 0 and the bottom at 300
	v2.goTo(1, 0, false);
	v2.touchDown(0);
	v2.drag(0, -100, 20);	// a finger up scrolls down the page
	v2.drag(0, -100, 40);
	v2.release(40);	// 5000 px/s: one bound further, which is the page's bottom
	CHECK_EQ(v2.moving(), true);
	CHECK_EQ(v2.step(260), false);
	CHECK_EQ(near(v2.vscroll(), 300), true);
	CHECK_EQ(v2.current(), 1);
	CHECK_EQ(v2.atEnd(), false);	// only inside the page: page 2 is still to read
	v2.touchDown(300);
	v2.drag(0, 100, 320);	// 200 along: the bottom is the nearer bound
	v2.release(340);	// a lone sample: no velocity, and the axis is moot: the bounds say 300
	CHECK_EQ(v2.step(560), false);
	CHECK_EQ(near(v2.vscroll(), 300), true);
	v2.touchDown(600);
	v2.drag(0, 150, 620);	// 150: an equal share, which keeps the page's top (nearest never hops ahead)
	v2.drag(0, 0, 630);
	v2.release(630);
	CHECK_EQ(v2.step(850), false);
	CHECK_EQ(near(v2.vscroll(), 0), true);

	// Fit Fill on a portrait page in a landscape view: it covers the view and crops top and bottom, so Right
	// still walks down the page and there is nothing to pan across
	Paged fp;
	fp.setView(400, 300);
	fp.setPages(3, 1.5);	// Fill draws it 400 x 600: 300 cropped at the bottom
	fp.setFit(Paged::FitFill);
	pl = fp.placements();
	CHECK_EQ(pl.size(), (size_t)1);
	CHECK_EQ(near(find(pl, 0).w, 400), true);
	CHECK_EQ(near(find(pl, 0).h, 600), true);
	CHECK_EQ(near(find(pl, 0).x, 0), true);
	CHECK_EQ(near(find(pl, 0).y, 0), true);	// top aligned: it is the bottom that crops
	CHECK_EQ(fp.vscroll(), 0.0);
	CHECK_EQ(fp.hscroll(), 0.0);
	fp.forward(0);	// a screenful (270) of the page's 300 of overflow
	CHECK_EQ(fp.step(180), false);
	CHECK_EQ(near(fp.vscroll(), 270), true);
	CHECK_EQ(near(find(fp.placements(), 0).y, -270), true);
	fp.forward(200);	// the part screenful to the page's bottom
	CHECK_EQ(fp.step(380), false);
	CHECK_EQ(near(fp.vscroll(), 300), true);
	CHECK_EQ(fp.atEnd(), false);	// a whole page still to go before the chapter's
	fp.forward(400);	// at the page's end: the next one, opened at its top
	CHECK_EQ(fp.step(580), false);
	CHECK_EQ(fp.current(), 1);
	CHECK_EQ(near(fp.vscroll(), 0), true);

	// Fit Fill on a landscape spread in a portrait-ish view: it covers the view and crops the sides, and ltr
	// pans from the page's left edge after the vertical
	Paged wf;
	wf.setView(400, 600);
	wf.setPages(3, 0.6);	// Fill draws it 1000 x 600: a page full tall, 600 over sideways
	wf.setFit(Paged::FitFill);
	pl = wf.placements();
	CHECK_EQ(pl.size(), (size_t)1);
	CHECK_EQ(near(find(pl, 0).w, 1000), true);
	CHECK_EQ(near(find(pl, 0).h, 600), true);
	CHECK_EQ(near(find(pl, 0).y, 0), true);
	CHECK_EQ(near(find(pl, 0).x, 0), true);	// the pan starts at the page's left edge, not centred
	wf.forward(0);	// nothing below to scroll: Right crosses a screen width, 360
	CHECK_EQ(wf.current(), 0);	// a step across never turns the page
	CHECK_EQ(wf.step(180), false);
	CHECK_EQ(near(wf.vscroll(), 0), true);
	CHECK_EQ(near(wf.hscroll(), 360), true);
	CHECK_EQ(near(find(wf.placements(), 0).x, -360), true);
	wf.forward(200);	// the last column ends flush at the page's right edge
	CHECK_EQ(wf.step(380), false);
	CHECK_EQ(near(wf.hscroll(), 600), true);
	CHECK_EQ(near(find(wf.placements(), 0).x, -600), true);
	CHECK_EQ(wf.atEnd(), false);
	wf.forward(400);	// the page's end: the next one, opened at its top and start edge
	CHECK_EQ(wf.step(580), false);
	CHECK_EQ(wf.current(), 1);
	CHECK_EQ(wf.hscroll(), 0.0);
	CHECK_EQ(near(find(wf.placements(), 1).x, 0), true);
	wf.back(600);	// Left back over the turn opens the previous page at its last column
	CHECK_EQ(wf.step(780), false);
	CHECK_EQ(wf.current(), 0);
	CHECK_EQ(near(wf.hscroll(), 600), true);
	wf.back(800);	// and back reverses forward: column by column…
	CHECK_EQ(wf.step(980), false);
	CHECK_EQ(near(wf.hscroll(), 240), true);
	wf.back(1000);	// …to the start edge
	CHECK_EQ(wf.step(1180), false);
	CHECK_EQ(near(wf.hscroll(), 0), true);
	wf.back(1200);	// at its start on the first page: nothing
	CHECK_EQ(wf.moving(), false);
	CHECK_EQ(wf.current(), 0);

	// rtl reads the spread the other way: the pan starts at the right edge and steps leftwards
	Paged wr;
	wr.setView(400, 600);
	wr.setPages(3, 0.6);
	wr.setFit(Paged::FitFill);
	wr.setRtl(true);
	CHECK_EQ(near(find(wr.placements(), 0).x, -600), true);	// right edge flush: hscroll 0 is the reading start
	wr.forward(0);
	CHECK_EQ(wr.step(180), false);
	CHECK_EQ(near(wr.hscroll(), 360), true);	// forward along the reading order: the page slides right
	CHECK_EQ(near(find(wr.placements(), 0).x, -240), true);
	wr.forward(200);
	CHECK_EQ(wr.step(380), false);
	CHECK_EQ(near(wr.hscroll(), 600), true);	// the page's end: its left edge flush
	CHECK_EQ(near(find(wr.placements(), 0).x, 0), true);
	wr.forward(400);	// the next page, opened at its right edge again
	CHECK_EQ(wr.step(580), false);
	CHECK_EQ(wr.current(), 1);
	CHECK_EQ(near(wr.hscroll(), 0), true);
	CHECK_EQ(near(find(wr.placements(), 1).x, -600), true);
	wr.back(600);	// back over the turn: the previous page at its end, the left column in rtl
	CHECK_EQ(wr.step(780), false);
	CHECK_EQ(wr.current(), 0);
	CHECK_EQ(near(wr.hscroll(), 600), true);
	CHECK_EQ(near(find(wr.placements(), 0).x, 0), true);
	wr.back(800);
	CHECK_EQ(wr.step(980), false);
	CHECK_EQ(near(wr.hscroll(), 240), true);
	CHECK_EQ(near(find(wr.placements(), 0).x, -360), true);
	wr.back(1000);
	CHECK_EQ(wr.step(1180), false);
	CHECK_EQ(near(wr.hscroll(), 0), true);
	wr.back(1200);	// at the chapter's start: nothing
	CHECK_EQ(wr.moving(), false);
	CHECK_EQ(wr.current(), 0);

	// a drag pans inside a wide page first and only carries the row once the pan hits its edge, as photo
	// viewers do
	Paged wd;
	wd.setView(400, 600);
	wd.setPages(3, 0.6);	// the same 1000 x 600 spreads, their centres 1000 apart
	wd.setFit(Paged::FitFill);
	wd.goTo(1, 0, false);
	CHECK_EQ(near(find(wd.placements(), 1).x, 0), true);
	wd.touchDown(10);
	wd.drag(100, 0, 20);	// at its start edge the pan has nothing left to take: the drag pulls the row, at half rate
	CHECK_EQ(wd.hscroll(), 0.0);
	CHECK_EQ(near(find(wd.placements(), 1).x, 50), true);	// the page slides right…
	CHECK_EQ(near(find(wd.placements(), 0).x, -950), true);	// …and page 0 follows at its edge, seam kept
	CHECK_EQ(wd.current(), 1);
	wd.release(20);	// a lone sample: no flick, the row snaps back
	CHECK_EQ(wd.moving(), true);
	CHECK_EQ(wd.step(240), false);
	CHECK_EQ(near(find(wd.placements(), 1).x, 0), true);
	wd.touchDown(300);
	wd.drag(-500, 0, 320);	// panning inside the page: the row stays put
	CHECK_EQ(near(wd.hscroll(), 500), true);
	CHECK_EQ(near(find(wd.placements(), 1).x, -500), true);
	CHECK_EQ(wd.current(), 1);
	wd.drag(-300, 0, 420);	// 100 of this pans on to the far edge, the other 200 pull the row 100 (half rate)
	CHECK_EQ(near(wd.hscroll(), 600), true);
	CHECK_EQ(wd.current(), 1);	// nowhere near page 2's centre yet
	CHECK_EQ(near(find(wd.placements(), 1).x, -700), true);
	CHECK_EQ(near(find(wd.placements(), 2).x, 300), true);	// the next page waits at the panned one's edge
	wd.drag(0, 0, 430);	// the finger rests: no velocity to release
	wd.release(430);	// slow and only 200 carried over: page 1's centre is still nearer, its pan stays at the end
	CHECK_EQ(wd.step(650), false);
	CHECK_EQ(wd.current(), 1);
	CHECK_EQ(near(wd.hscroll(), 600), true);
	CHECK_EQ(near(find(wd.placements(), 1).x, -600), true);	// its right edge flush with the view

	// setFit cycles the three fits with the current page kept, and drops the offsets a new fit can't hold
	Paged sw;
	sw.setView(400, 600);
	sw.setPages(3, 1.5);
	sw.setPageSize(1, 800, 600);	// a spread, page 1: aspect 0.75
	sw.goTo(1, 0, false);
	sw.setFit(Paged::FitFill);	// covers the view: drawn 800 x 600, 400 to pan
	CHECK_EQ(sw.current(), 1);
	CHECK_EQ(near(find(sw.placements(), 1).w, 800), true);
	sw.forward(0);
	CHECK_EQ(sw.step(180), false);
	CHECK_EQ(near(sw.hscroll(), 360), true);
	sw.setFit(Paged::FitPage);	// the spread fits: its pan is gone, the page sits centred on its place
	CHECK_EQ(sw.current(), 1);
	CHECK_EQ(sw.hscroll(), 0.0);
	CHECK_EQ(near(find(sw.placements(), 1).w, 400), true);
	CHECK_EQ(near(find(sw.placements(), 1).x, 0), true);
	CHECK_EQ(near(find(sw.placements(), 1).y, 150), true);
	sw.setFit(Paged::FitWidth);	// 400 wide too: shorter than the view, so centred down as Page's is
	CHECK_EQ(sw.current(), 1);
	CHECK_EQ(near(find(sw.placements(), 1).w, 400), true);
	sw.setFit(Paged::FitFill);	// Fill again: the spread is back and page 1 opens at its start edge
	CHECK_EQ(sw.current(), 1);
	CHECK_EQ(near(find(sw.placements(), 1).w, 800), true);
	CHECK_EQ(sw.hscroll(), 0.0);
	CHECK_EQ(near(find(sw.placements(), 1).x, 0), true);

	// goTo: animated glides the row with current() crossing to the target, plain jumps
	Paged g;
	g.setView(400, 600);
	g.setPages(5);
	g.goTo(2, 0, true);
	CHECK_EQ(g.moving(), true);
	CHECK_EQ(g.step(60), true);	// 0.704 of the way: still nearer page 1
	CHECK_EQ(g.current(), 1);
	CHECK_EQ(g.step(90), true);	// past the middle of the row's travel
	CHECK_EQ(g.current(), 2);
	CHECK_EQ(g.step(180), false);
	CHECK_EQ(near(find(g.placements(), 2).x, 0), true);
	g.goTo(0, 300, false);	// no animation, straight to the page
	CHECK_EQ(g.moving(), false);
	CHECK_EQ(g.current(), 0);
	// a touch stops a slide where it is and the release snaps from there (as in Strip)
	g.goTo(3, 1000, true);
	CHECK_EQ(g.step(1090), true);	// 0.875 of the 0→1200 glide: 1050
	g.touchDown(1100);
	CHECK_EQ(g.moving(), false);
	CHECK_EQ(g.step(1200), false);
	CHECK_EQ(g.current(), 3);	// the middle is nearer page 3's centre already
	g.release(1250);
	CHECK_EQ(g.moving(), true);
	CHECK_EQ(g.step(1470), false);
	CHECK_EQ(near(find(g.placements(), 3).x, 0), true);

	// wanted: the current page, then up to ahead in reading order, then up to behind; rtl reads the same numbers
	CHECK_EQ(g.wanted(2, 1), std::vector<int>({3, 4, 2}));
	g.goTo(1, 1500, false);
	CHECK_EQ(g.wanted(3, 3), std::vector<int>({1, 2, 3, 4, 0}));
	g.setRtl(true);
	CHECK_EQ(g.wanted(2, 1), std::vector<int>({1, 2, 3, 0}));
	CHECK_EQ(g.wanted(-2, -2), std::vector<int>({1}));
	std::vector<int> all = g.wanted(99, 99);
	CHECK_EQ(all.size(), (size_t)5);
	std::set<int> once(all.begin(), all.end());
	CHECK_EQ(once.size(), (size_t)5);

	// a real page size redraws the row without moving the page being shown
	Paged q;
	q.setView(400, 600);
	q.setPages(4, 1.5);
	q.goTo(2, 0, false);
	q.setPageSize(2, 400, 1200);	// now 200 x 600 at fit Page: its own centre stays, its neighbours slide
	CHECK_EQ(q.current(), 2);
	CHECK_EQ(q.moving(), false);
	pl = q.placements();
	CHECK_EQ(near(find(pl, 2).x, 100), true);	// centred at the new, narrower width
	CHECK_EQ(near(find(pl, 2).w, 200), true);
	CHECK_EQ(near(find(pl, 2).h, 600), true);
	q.setPageSize(1, 400, 1200);	// a neighbour narrows too: the shown page does not budge
	CHECK_EQ(q.current(), 2);
	CHECK_EQ(near(find(q.placements(), 2).x, 100), true);
	q.setPageSize(2, 0, 500);	// bad sizes are ignored, as in Strip
	CHECK_EQ(near(find(q.placements(), 2).w, 200), true);
	// and a tall page that turns short mid-read keeps no scroll below the view
	Paged c2;
	c2.setView(400, 600);
	c2.setPages(3, 1.5);
	c2.setFit(Paged::FitWidth);
	c2.setPageSize(1, 400, 1200);	// 600 px over: one whole screenful and 60
	c2.goTo(1, 0, false);
	c2.forward(0);
	CHECK_EQ(c2.step(180), false);
	CHECK_EQ(near(c2.vscroll(), 540), true);	// a full screenful, a part one would not be enough to stop on
	c2.setPageSize(1, 400, 500);	// suddenly it fits
	CHECK_EQ(c2.current(), 1);
	CHECK_EQ(near(c2.vscroll(), 0), true);
	CHECK_EQ(near(find(c2.placements(), 1).h, 500), true);
	CHECK_EQ(near(find(c2.placements(), 1).y, 50), true);	// centred again

	// zoom: the page grows past the view both ways, the content under the focus keeps its place, Right walks
	// through it in reading order before it turns, and a drag pans inside before it carries the row
	Paged pz;
	pz.setView(400, 600);
	pz.setPages(3, 1.5);	// at the fit 400 x 600
	pz.goTo(1, 0, false);
	pz.setZoom(2, 200, 300);
	CHECK_EQ(near(pz.zoom(), 2), true);
	CHECK_EQ(pz.current(), 1);
	CHECK_EQ(near(pz.hscroll(), 200), true);	// (0 + 200) * 2 - 200
	CHECK_EQ(near(pz.vscroll(), 300), true);	// (0 + 300) * 2 - 300
	pl = pz.placements();
	CHECK_EQ(near(find(pl, 1).w, 800), true);
	CHECK_EQ(near(find(pl, 1).h, 1200), true);
	CHECK_EQ(near(find(pl, 1).x, -200), true);
	CHECK_EQ(near(find(pl, 1).y, -300), true);
	pz.forward(0);	// one screenful down the page first
	CHECK_EQ(pz.step(180), false);
	CHECK_EQ(near(pz.vscroll(), 600), true);	// its bottom: 540 would pass it
	CHECK_EQ(pz.current(), 1);
	pz.forward(200);	// then across, one screen width, back at the top
	CHECK_EQ(pz.step(380), false);
	CHECK_EQ(near(pz.hscroll(), 400), true);
	CHECK_EQ(pz.vscroll(), 0.0);
	CHECK_EQ(pz.current(), 1);
	pz.forward(400);	// the second column: a plain screenful again
	CHECK_EQ(pz.step(580), false);
	CHECK_EQ(near(pz.vscroll(), 540), true);
	pz.forward(600);	// the part screenful to the page's bottom
	CHECK_EQ(pz.step(780), false);
	CHECK_EQ(near(pz.vscroll(), 600), true);
	pz.forward(800);	// at the page's end: the next one, at its top and start edge
	CHECK_EQ(pz.step(980), false);
	CHECK_EQ(pz.current(), 2);
	CHECK_EQ(pz.vscroll(), 0.0);
	CHECK_EQ(pz.hscroll(), 0.0);
	pz.back(1000);	// Left back over the turn opens the previous page at its end
	CHECK_EQ(pz.step(1180), false);
	CHECK_EQ(pz.current(), 1);
	CHECK_EQ(near(pz.vscroll(), 600), true);
	CHECK_EQ(near(pz.hscroll(), 400), true);
	// a finger pans inside the zoomed page first, and only past its edge moves the row (as Fill does)
	Paged pd;
	pd.setView(400, 600);
	pd.setPages(3, 1.5);
	pd.goTo(1, 0, false);
	pd.setZoom(2, 200, 300);	// h 200, v 300
	pd.touchDown(0);
	pd.drag(-100, 0, 10);	// a finger left: across the page toward its end
	CHECK_EQ(near(pd.hscroll(), 300), true);
	CHECK_EQ(pd.current(), 1);
	pd.drag(-500, 0, 20);	// 100 to the page's edge, the other 400 carry the row on
	CHECK_EQ(near(pd.hscroll(), 400), true);
	CHECK_EQ(pd.current(), 1);	// not yet page 2's centre
	pd.drag(0, -100, 30);	// and down inside it: the row's vertical is the page's pan
	CHECK_EQ(near(pd.vscroll(), 400), true);
	pd.release(400);	// it rests: no flick
	CHECK_EQ(pd.step(620), false);
	CHECK_EQ(pd.current(), 1);
	// zoomed, a pan inside the page stays where the finger let it go: no snap to a screenful's bound (at the fit a
	// page bigger than the screen still steps a screenful at a time)
	{
		Paged pf;
		pf.setView(400, 600);
		pf.setPages(3, 1.5);
		pf.goTo(1, 0, false);
		pf.setZoom(2, 200, 300);	// h 200, v 300
		pf.touchDown(0);
		pf.drag(0, -130, 10);	// down the page by 130: v 430, between bounds
		pf.drag(-70, 0, 20);	// and across by 70: h 270
		pf.release(1000);	// rested: no flick
		pf.step(1300);
		CHECK_EQ(pf.current(), 1);
		CHECK_EQ(near(pf.vscroll(), 430), true);
		CHECK_EQ(near(pf.hscroll(), 270), true);
	}
	// zoomed, a quick swipe across glides on past where the finger left it (issue #8), and stays inside the page
	{
		Paged pg;
		pg.setView(400, 600);
		pg.setPages(3, 1.5);
		pg.goTo(1, 0, false);
		pg.setZoom(2, 200, 300);	// h 200 of 400
		pg.touchDown(0);
		pg.drag(-40, 0, 10);
		pg.drag(-40, 0, 20);	// 80 px in 20 ms: 4000 px/s across
		pg.release(25);
		CHECK_EQ(pg.moving(), true);
		pg.step(2000);
		CHECK_EQ(pg.current(), 1);
		CHECK_EQ(pg.hscroll() > 280 + 1, true);	// further than the finger took it
		CHECK_EQ(pg.hscroll() <= 400 + 0.5, true);	// and not past the page's end
	}
	// a quick nudge isn't a turn: a flick turns the page only once the row has moved 10 % of the screen
	{
		Paged pn;
		pn.setView(400, 600);
		pn.setPages(3, 1.5);
		pn.goTo(1, 0, false);
		pn.touchDown(0);
		pn.drag(-15, 0, 10);
		pn.drag(-15, 0, 20);	// 30 px (under 40) at 1500 px/s
		pn.release(25);
		pn.step(1000);
		CHECK_EQ(pn.current(), 1);
		pn.touchDown(2000);
		pn.drag(-25, 0, 2010);
		pn.drag(-25, 0, 2020);	// 50 px at 2500 px/s: a turn
		pn.release(2025);
		pn.step(3000);
		CHECK_EQ(pn.current(), 2);
	}
	// right to left zooms about the centre the same way: h still runs with the reading order, from the right edge
	Paged rz;
	rz.setView(400, 600);
	rz.setPages(3, 1.5);
	rz.setRtl(true);
	rz.goTo(1, 0, false);
	rz.setZoom(2, 200, 300);
	CHECK_EQ(rz.current(), 1);
	CHECK_EQ(near(rz.hscroll(), 200), true);
	pl = rz.placements();
	CHECK_EQ(near(find(pl, 1).x, -200), true);	// the same page position, mirrored about the row
	CHECK_EQ(near(find(pl, 1).w, 800), true);
	// and back to the fit: what was under the middle is again, the page whole
	Paged pz1;
	pz1.setView(400, 600);
	pz1.setPages(3, 1.5);
	pz1.goTo(1, 0, false);
	pz1.setZoom(2, 200, 300);
	pz1.setZoom(1, 200, 300);
	CHECK_EQ(near(pz1.zoom(), 1), true);
	CHECK_EQ(pz1.current(), 1);
	CHECK_EQ(pz1.hscroll(), 0.0);
	CHECK_EQ(pz1.vscroll(), 0.0);
	pl = pz1.placements();
	CHECK_EQ(near(find(pl, 1).w, 400), true);
	CHECK_EQ(near(find(pl, 1).h, 600), true);
	pz1.setZoom(0.2, 200, 300);	// under the fit is no zoom at all
	CHECK_EQ(near(pz1.zoom(), 1), true);

	// no pages: the whole surface is inert
	Paged e;
	e.setView(400, 600);
	CHECK_EQ(e.pageCount(), 0);
	CHECK_EQ(e.current(), -1);
	CHECK_EQ(e.placements().size(), (size_t)0);
	CHECK_EQ(e.atEnd(), false);
	CHECK_EQ(e.wanted(3, 2).size(), (size_t)0);
	e.goTo(0, 0, true);
	e.forward(0);
	e.back(0);
	e.touchDown(0);
	e.drag(50, 50, 10);
	e.release(20);
	CHECK_EQ(e.moving(), false);
	CHECK_EQ(e.step(100), false);
	e.setPages(2, 0);	// a nonsense aspect falls back to the comic's page
	CHECK_EQ(near(find(e.placements(), 0).h, 600), true);
	CHECK_EQ(e.current(), 0);
}

// Issue #15: a downloaded chapter and its online chapter keep one place, under the source's ids
static void testMangaStoreLinkedDownloads()
{
	const std::string path = "/sd/Manga/Ember/Chapter 3.cbz";
	const std::string cid = "src:mangadex:ch-3", sid = "src:mangadex:ember";
	const std::string local = "local:/sd/Manga/Ember";

	// the canonical key: a linked file reads and writes the source chapter's place; an unlinked one keeps its own
	{
		MangaStore m;
		CHECK_EQ(m.canonicalChapter(path), path);
		CHECK_EQ((bool)(m.linkChapter(path, cid, sid) == MangaStore::Link::Linked), true);
		CHECK_EQ((bool)(m.linkChapter(path, cid, sid) == MangaStore::Link::Same), true);
		CHECK_EQ(m.canonicalChapter(path), cid);
		CHECK_EQ(m.canonicalChapter("/sd/Manga/Ember/Extra.cbz"), std::string("/sd/Manga/Ember/Extra.cbz"));
		MangaSeries ls;
		ls.id = local;
		m.putSeries(ls);
		// the downloaded copy read (from On this handheld): its place is visible from the online id
		ChapterProgress p;
		p.seriesId = local;
		p.chapterId = path;
		p.page = 6;
		p.pages = 20;
		p.at = 1000;
		m.setProgress(p);
		const ChapterProgress* on = m.progress(cid);
		CHECK_EQ((bool)(on != nullptr), true);
		CHECK_EQ(on->page, 6);
		CHECK_EQ(on->seriesId, sid);
		CHECK_EQ((bool)(m.progress(path) == on), true);
		CHECK_EQ(m.history(10).size(), (size_t)1);	// one row, not two
		CHECK_EQ(m.series(local)->lastRead, (int64_t)1000);	// its folder's series still moves up the library
		// read online further: the copy opens there too
		p.seriesId = sid;
		p.chapterId = cid;
		p.page = 19;
		p.at = 2000;
		m.setProgress(p);
		CHECK_EQ(m.progress(path)->page, 19);
		CHECK_EQ(m.progress(path)->read, true);
		// the folder's series counts it read, by its path; an unlinked chapter of it doesn't
		CHECK_EQ(m.unread(local, {path, "/sd/Manga/Ember/Extra.cbz"}), 1);
		// marked unread from the folder's page: the one place changes
		m.markRead(local, {path}, false);
		CHECK_EQ(m.progress(cid)->read, false);
		CHECK_EQ(m.history(10).size(), (size_t)1);
	}

	// the migration: a place under the path and one under the source id merge into the source's, once
	{
		MangaStore m;
		ChapterProgress a;	// read online first
		a.seriesId = sid;
		a.chapterId = cid;
		a.page = 3;
		a.pages = 20;
		a.at = 100;
		m.setProgress(a);
		ChapterProgress b;	// then further in the downloaded copy, later
		b.seriesId = local;
		b.chapterId = path;
		b.page = 12;
		b.pages = 20;
		b.at = 500;
		m.setProgress(b);
		m.markRead(sid, {cid}, true);	// and marked read online
		CHECK_EQ(m.history(10).size(), (size_t)2);
		CHECK_EQ((bool)(m.linkChapter(path, cid, sid) == MangaStore::Link::Merged), true);
		std::vector<ChapterProgress> h = m.history(10);
		CHECK_EQ(h.size(), (size_t)1);
		CHECK_EQ(h[0].chapterId, cid);
		CHECK_EQ(h[0].seriesId, sid);
		CHECK_EQ(h[0].page, 12);	// the later place
		CHECK_EQ(h[0].at, (int64_t)500);
		CHECK_EQ(h[0].read, true);	// read in either
		// linked again (the next scan): nothing moves
		CHECK_EQ((bool)(m.linkChapter(path, cid, sid) == MangaStore::Link::Same), true);
		CHECK_EQ(m.history(10).size(), (size_t)1);
	}
	// a place only under the path moves to the source id; the earlier one wins nothing when it is older
	{
		MangaStore m;
		ChapterProgress b;
		b.seriesId = local;
		b.chapterId = path;
		b.page = 4;
		b.pages = 20;
		b.at = 50;
		m.setProgress(b);
		ChapterProgress a;
		a.seriesId = sid;
		a.chapterId = "src:mangadex:ch-4";
		a.page = 9;
		a.at = 900;
		m.setProgress(a);
		CHECK_EQ((bool)(m.linkChapter(path, cid, sid) == MangaStore::Link::Moved), true);
		CHECK_EQ(m.progress(cid)->page, 4);
		CHECK_EQ(m.progress(cid)->seriesId, sid);
		CHECK_EQ(m.progressOf(local).size(), (size_t)0);
		CHECK_EQ(m.history(10).size(), (size_t)2);
	}
}

static void testMangaStoreBookmarks()
{
	// a page's bookmark is put and taken away, kept in order, saved with the chapter's place and left alone by it
	std::string dir = "/tmp/bp-test-manga-marks-" + std::to_string((long)getpid());
	const std::string sid = "local:/sd/Manga/Ember", cid = "/sd/Manga/Ember/Chapter 1.cbz";
	{
		MangaStore m;
		CHECK_EQ(m.load(dir), true);
		CHECK_EQ(m.bookmarks(cid).size(), (size_t)0);
		CHECK_EQ(m.toggleBookmark(sid, cid, 7), true);	// (before any place was saved)
		CHECK_EQ(m.toggleBookmark(sid, cid, 2), true);
		CHECK_EQ(m.toggleBookmark(sid, cid, 11), true);
		CHECK_EQ(m.toggleBookmark(sid, cid, 7), false);
		CHECK_EQ(m.toggleBookmark(sid, "", 1), false);
		CHECK_EQ(m.bookmarks(cid).size(), (size_t)2);
		CHECK_EQ(m.bookmarks(cid)[0], 2);
		CHECK_EQ(m.bookmarks(cid)[1], 11);
		CHECK_EQ(m.history(10).size(), (size_t)0);	// a mark alone is not a chapter read
		ChapterProgress p;
		p.seriesId = sid;
		p.chapterId = cid;
		p.page = 5;
		p.pages = 20;
		p.at = 100;
		m.setProgress(p);
		CHECK_EQ(m.bookmarks(cid).size(), (size_t)2);
		CHECK_EQ(m.save(), true);
	}
	{
		MangaStore m;
		CHECK_EQ(m.load(dir), true);
		CHECK_EQ(m.progress(cid)->page, 5);
		CHECK_EQ(m.bookmarks(cid).size(), (size_t)2);
		CHECK_EQ(m.bookmarks(cid)[1], 11);
	}
	std::string rm = "rm -rf '" + dir + "'";
	(void)!system(rm.c_str());
}

static void testMangaStore()
{
	// an extension's series found again under a new id: its entry, heart and chapters' places move over
	{
		MangaStore m;
		MangaSeries old;
		old.id = "src:java:9:1749";
		old.title = "Genius";
		old.added = 500;
		old.inLibrary = true;
		m.putSeries(old);
		ChapterProgress c1;
		c1.seriesId = old.id;
		c1.chapterId = "src:java:9:20";
		c1.chapterTitle = "Chapter 1";
		c1.page = 4;
		c1.pages = 10;
		c1.at = 900;
		m.setProgress(c1);
		MangaSeries fresh;
		fresh.id = "src:java:9:3";
		fresh.title = "Genius";
		fresh.added = 800;
		fresh.inLibrary = false;
		m.putSeries(fresh);
		m.moveSeries(old.id, fresh.id);
		CHECK_EQ(m.series(old.id) == nullptr, true);
		CHECK_EQ(m.series(fresh.id)->inLibrary, true);
		CHECK_EQ(m.series(fresh.id)->added, (int64_t)500);
		CHECK_EQ(m.progressOf(fresh.id).size(), (size_t)1);
		m.moveChapters({{"src:java:9:20", "src:java:9:7"}});
		CHECK_EQ(m.progress("src:java:9:20") == nullptr, true);
		CHECK_EQ(m.progress("src:java:9:7")->page, 4);
		CHECK_EQ(m.progress("src:java:9:7")->seriesId, std::string("src:java:9:3"));
	}
	// Incognito mode: the place is kept, the History doesn't move (a new chapter hidden, a known one keeps its time)
	{
		MangaStore a;
		MangaSeries sr;
		sr.id = "local:/anon";
		sr.title = "Anon";
		a.putSeries(sr);
		ChapterProgress seen;
		seen.seriesId = sr.id;
		seen.chapterId = "anon-1";
		seen.page = 2;
		seen.pages = 10;
		seen.at = 1000;
		a.setProgress(seen);
		ChapterProgress quiet = seen;
		quiet.page = 5;
		quiet.at = 2000;
		a.setProgress(quiet, false);
		CHECK_EQ(a.progress("anon-1")->page, 5);
		CHECK_EQ(a.progress("anon-1")->at, (int64_t)1000);
		CHECK_EQ(a.series(sr.id)->lastRead, (int64_t)1000);
		ChapterProgress fresh = seen;
		fresh.chapterId = "anon-2";
		fresh.page = 1;
		fresh.at = 3000;
		a.setProgress(fresh, false);
		CHECK_EQ(a.progress("anon-2")->page, 1);
		CHECK_EQ(a.progress("anon-2")->hidden, true);
		CHECK_EQ(a.history(10).size(), (size_t)1);
		CHECK_EQ(a.history(10)[0].chapterId, std::string("anon-1"));
	}
	char tmpl[] = "/tmp/bp-manga-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made;
	std::string state = root + "/state";

	MangaStore st;
	CHECK_EQ(st.load(state), true);		// no files yet: an empty store
	CHECK_EQ(st.library().size(), size_t(0));
	CHECK_EQ(st.history(10).size(), size_t(0));
	CHECK_EQ(st.continueReading(10).size(), size_t(0));

	uint64_t serial = st.serial();
	MangaSeries a;
	a.id = "local:/data/Manga/Ember Lantern";
	a.title = "Ember Lantern";
	a.source = "local";
	a.cover = "/data/Manga/cover.jpg";
	a.added = 1000;
	st.putSeries(a);
	CHECK_EQ(st.serial() > serial, true);	// every change grows the serial

	MangaSeries b;
	b.id = "local:/data/Manga/Quiet Harbor";
	b.title = "Quiet Harbor";
	b.source = "local";
	b.added = 2000;
	b.readingMode = "strip";
	st.putSeries(b);

	// a title with the characters a TSV can't hold
	MangaSeries c;
	c.id = "local:/data/Manga/Tab\tName";
	c.title = "Tab\there\nNew line\\Back";
	c.source = "local";
	c.added = 3000;
	st.putSeries(c);

	// a chapter read to the middle: not read
	ChapterProgress p;
	p.seriesId = a.id;
	p.chapterId = "local:/data/Manga/Ember Lantern/Ch 01";
	p.chapterTitle = "Chapter 1";
	p.page = 4;
	p.pages = 20;
	p.at = 5000;
	st.setProgress(p);

	// a chapter read to its last page: read
	ChapterProgress last;
	last.seriesId = a.id;
	last.chapterId = "local:/data/Manga/Ember Lantern/Ch 02";
	last.chapterTitle = "Chapter 2";
	last.page = 19;
	last.pages = 20;
	last.at = 6000;
	st.setProgress(last);

	// a chapter of another series
	ChapterProgress q;
	q.seriesId = b.id;
	q.chapterId = "local:/data/Manga/Quiet Harbor/Ch 01";
	q.chapterTitle = "Chapter 1";
	q.page = 2;
	q.pages = 15;
	q.at = 7000;
	st.setProgress(q);

	const ChapterProgress* e = st.progress(p.chapterId);
	CHECK_EQ(e != nullptr, true);
	if (e)
	{
		CHECK_EQ(e->read, false);
		CHECK_EQ(e->page, 4);
		CHECK_EQ(e->pages, 20);
	}
	e = st.progress(last.chapterId);
	CHECK_EQ(e != nullptr, true);
	if (e) CHECK_EQ(e->read, true);
	// the series was read when its chapter was
	const MangaSeries* sa = st.series(a.id);
	CHECK_EQ(sa != nullptr, true);
	if (sa) CHECK_EQ(sa->lastRead, (int64_t)6000);

	// saved and read back into another store
	CHECK_EQ(st.save(), true);
	MangaStore st2;
	CHECK_EQ(st2.load(state), true);
	std::vector<MangaSeries> lib = st2.library();
	CHECK_EQ(lib.size(), size_t(3));
	if (lib.size() == 3)
	{
		CHECK_EQ(lib[0].id, b.id);		// the one read most recently first (7000)
		CHECK_EQ(lib[0].title, b.title);
		CHECK_EQ(lib[0].source, b.source);
		CHECK_EQ(lib[0].cover, std::string(""));
		CHECK_EQ(lib[0].added, (int64_t)2000);
		CHECK_EQ(lib[0].lastRead, (int64_t)7000);
		CHECK_EQ(lib[0].inLibrary, true);
		CHECK_EQ(lib[0].readingMode, std::string("strip"));
		CHECK_EQ(lib[1].id, a.id);		// then the one read before it (6000)
		CHECK_EQ(lib[1].title, a.title);
		CHECK_EQ(lib[1].source, a.source);
		CHECK_EQ(lib[1].cover, a.cover);
		CHECK_EQ(lib[1].added, (int64_t)1000);
		CHECK_EQ(lib[1].lastRead, (int64_t)6000);
		CHECK_EQ(lib[1].inLibrary, true);
		CHECK_EQ(lib[1].readingMode, std::string(""));
		CHECK_EQ(lib[2].id, c.id);		// then the one never read, by title
		CHECK_EQ(lib[2].title, c.title);	// the tabs, the newline and the backslash came back
		CHECK_EQ(lib[2].source, c.source);
		CHECK_EQ(lib[2].added, (int64_t)3000);
		CHECK_EQ(lib[2].lastRead, (int64_t)0);
		CHECK_EQ(lib[2].inLibrary, true);
	}
	e = st2.progress(p.chapterId);
	CHECK_EQ(e != nullptr, true);
	if (e)
	{
		CHECK_EQ(e->seriesId, p.seriesId);
		CHECK_EQ(e->chapterId, p.chapterId);
		CHECK_EQ(e->chapterTitle, p.chapterTitle);
		CHECK_EQ(e->page, 4);
		CHECK_EQ(e->pages, 20);
		CHECK_EQ(e->read, false);
		CHECK_EQ(e->at, (int64_t)5000);
		CHECK_EQ(e->hidden, false);
	}
	e = st2.progress(last.chapterId);
	CHECK_EQ(e != nullptr, true);
	if (e) CHECK_EQ(e->read, true);
	CHECK_EQ(st2.progress("local:/nothing") == nullptr, true);

	// the files say what they are
	{
		std::ifstream f(state + "/manga/library.tsv");
		std::string line;
		std::getline(f, line);
		CHECK_EQ(line, std::string("# banana-player manga library v1"));
		std::ifstream g(state + "/manga/progress.tsv");
		std::getline(g, line);
		CHECK_EQ(line, std::string("# banana-player manga progress v1"));
		std::getline(g, line);	// a chapter's line: the hidden column, then the place inside the page, last
		CHECK_EQ(line.size() > 8 && line.compare(line.size() - 8, 8, "\t0\t0.000") == 0, true);
	}

	// continue reading: each series' latest unfinished chapter, newest first
	std::vector<ChapterProgress> cont = st.continueReading(10);
	CHECK_EQ(cont.size(), size_t(2));
	if (cont.size() == 2)
	{
		CHECK_EQ(cont[0].chapterId, q.chapterId);
		CHECK_EQ(cont[1].chapterId, p.chapterId);
	}
	CHECK_EQ(st.continueReading(1).size(), size_t(1));
	if (!st.continueReading(1).empty()) CHECK_EQ(st.continueReading(1)[0].chapterId, q.chapterId);
	CHECK_EQ(st.continueReading(0).size(), size_t(0));

	// the history: every chapter opened, newest first
	std::vector<ChapterProgress> hist = st.history(10);
	CHECK_EQ(hist.size(), size_t(3));
	if (hist.size() == 3)
	{
		CHECK_EQ(hist[0].chapterId, q.chapterId);
		CHECK_EQ(hist[1].chapterId, last.chapterId);
		CHECK_EQ(hist[2].chapterId, p.chapterId);
	}
	CHECK_EQ(st.history(2).size(), size_t(2));

	// the history as series rows: one per series, its newest chapter, newest first
	std::vector<ChapterProgress> bySeries = st.historyBySeries(10);
	CHECK_EQ(bySeries.size(), size_t(2));
	if (bySeries.size() == 2)
	{
		CHECK_EQ(bySeries[0].chapterId, q.chapterId);		// Quiet Harbor's one chapter, the newest (7000)
		CHECK_EQ(bySeries[1].chapterId, last.chapterId);	// Ember Lantern's newest (6000), not p (5000)
	}
	CHECK_EQ(st.historyBySeries(1).size(), size_t(1));
	if (!st.historyBySeries(1).empty()) CHECK_EQ(st.historyBySeries(1)[0].chapterId, q.chapterId);
	CHECK_EQ(st.historyBySeries(0).size(), size_t(0));

	// a newer chapter takes its series' row rather than adding one
	ChapterProgress newer;
	newer.seriesId = a.id;
	newer.chapterId = "local:/data/Manga/Ember Lantern/Ch 05";
	newer.chapterTitle = "Chapter 5";
	newer.page = 1;
	newer.pages = 10;
	newer.at = 9000;
	st.setProgress(newer);
	bySeries = st.historyBySeries(10);
	CHECK_EQ(bySeries.size(), size_t(2));
	if (bySeries.size() == 2)
	{
		CHECK_EQ(bySeries[0].chapterId, newer.chapterId);
		CHECK_EQ(bySeries[1].chapterId, q.chapterId);
	}
	// a hidden chapter leaves the row to the series' next newest one; all hidden: no series row
	st.clearHistorySince(9000);
	bySeries = st.historyBySeries(10);
	CHECK_EQ(bySeries.size(), size_t(2));
	if (bySeries.size() == 2) CHECK_EQ(bySeries[1].chapterId, last.chapterId);

	// marked read and unread
	std::vector<std::string> chapters = {"local:/data/Manga/Ember Lantern/Ch 01", "local:/data/Manga/Ember Lantern/Ch 03"};
	CHECK_EQ(st.unread(a.id, chapters), 2);
	st.markRead(a.id, chapters, true);
	CHECK_EQ(st.unread(a.id, chapters), 0);
	e = st.progress("local:/data/Manga/Ember Lantern/Ch 03");
	CHECK_EQ(e != nullptr, true);
	if (e) CHECK_EQ(e->read, true);
	st.markRead(a.id, chapters, false);
	CHECK_EQ(st.unread(a.id, chapters), 2);
	// a chapter of another series doesn't answer for this one
	st.markRead(a.id, {"local:/data/Manga/Ember Lantern/Ch 01"}, true);
	CHECK_EQ(st.unread(b.id, {"local:/data/Manga/Ember Lantern/Ch 01"}), 1);

	// taking a series out of the library and back
	st.setInLibrary(a.id, false);
	CHECK_EQ(st.library().size(), size_t(2));
	CHECK_EQ(st.series(a.id) != nullptr, true);
	st.setInLibrary(a.id, true);
	CHECK_EQ(st.library().size(), size_t(3));

	// a series goes with its chapters' progress
	st.removeSeries(b.id);
	CHECK_EQ(st.series(b.id) == nullptr, true);
	CHECK_EQ(st.progress(q.chapterId) == nullptr, true);
	CHECK_EQ(st.library().size(), size_t(2));

	// a chapter opened again: it is unfinished, so it is in the Continue reading strip
	ChapterProgress again;
	again.seriesId = a.id;
	again.chapterId = "local:/data/Manga/Ember Lantern/Ch 04";
	again.chapterTitle = "Chapter 4";
	again.page = 2;
	again.pages = 15;
	again.at = 8000;
	st.setProgress(again);

	// the history cleared: the History list goes, the reading progress stays
	st.clearHistory();
	CHECK_EQ(st.history(50).size(), size_t(0));
	CHECK_EQ(st.historyBySeries(50).size(), size_t(0));	// (its rows go with it)
	CHECK_EQ(st.library().size(), size_t(2));
	// the read mark and the page to resume are still there
	e = st.progress(p.chapterId);
	CHECK_EQ(e != nullptr, true);
	if (e)
	{
		CHECK_EQ(e->read, true);
		CHECK_EQ(e->page, 4);
		CHECK_EQ(e->pages, 20);
	}
	e = st.progress("local:/data/Manga/Ember Lantern/Ch 03");
	CHECK_EQ(e != nullptr, true);
	if (e) CHECK_EQ(e->read, false);
	// so the unread counts are the ones before the clear
	CHECK_EQ(st.unread(a.id, chapters), 1);
	// and the Continue reading strip goes with the History (the owner's call: a clear clears what was being read);
	// the place itself stays, so opening the chapter again resumes there
	std::vector<ChapterProgress> cont2 = st.continueReading(10);
	CHECK_EQ(cont2.size(), size_t(0));

	// a chapter read again is in the History again
	st.setProgress(again);
	std::vector<ChapterProgress> hist2 = st.history(50);
	CHECK_EQ(hist2.size(), size_t(1));	// the chapters cleared before are still out of it
	if (!hist2.empty()) CHECK_EQ(hist2[0].chapterId, again.chapterId);

	// a broken line in either file is skipped; the rest of the file loads
	std::string bad = root + "/bad";
	mkdir(bad.c_str(), 0755);
	mkdir((bad + "/manga").c_str(), 0755);
	{
		std::ofstream f(bad + "/manga/library.tsv");
		f << "# banana-player manga library v1\n";
		f << "local:/A\tAlpha\tlocal\t\t10\t20\t1\t\n";
		f << "this line has no fields\n";
		f << "local:/B\tBeta\tlocal\t\t30\t40\t0\tstrip\n";
		f << "local:/C\tToo\tfew\n";
		f << "local:/D\tDelta\tlocal\t\t50\t60\t1\tltr\tcolumns\ta\tlater\n";	// a later version's extra columns
	}
	{
		std::ofstream f(bad + "/manga/progress.tsv");
		f << "# banana-player manga progress v1\n";
		f << "local:/A\tlocal:/A/c1\tOne\t3\t10\t0\t700\n";		// an older file: no hidden column
		f << "rubbish\n";
		f << "local:/A\tlocal:/A/c2\tTwo\n";
		f << "local:/A\tlocal:/A/c3\tThree\t1\t5\t0\t800\tignored\n";	// a later version's extra column
		f << "local:/A\tlocal:/A/c4\tFour\t2\t8\t0\t900\t1\n";		// cleared from the History
		f << "local:/A\tlocal:/A/c5\tFive\t2\t8\t0\t950\t0\n";
	}
	MangaStore broken;
	CHECK_EQ(broken.load(bad), true);
	CHECK_EQ(broken.library().size(), size_t(2));	// B is out of the library
	CHECK_EQ(broken.series("local:/A") != nullptr, true);
	CHECK_EQ(broken.series("local:/B") != nullptr, true);
	CHECK_EQ(broken.series("local:/C") == nullptr, true);
	CHECK_EQ(broken.series("local:/D") != nullptr, true);
	if (const MangaSeries* d = broken.series("local:/D"))
	{
		CHECK_EQ(d->title, std::string("Delta"));
		CHECK_EQ(d->readingMode, std::string("ltr"));
		CHECK_EQ(d->lastRead, (int64_t)60);
	}
	CHECK_EQ(broken.progress("local:/A/c1") != nullptr, true);
	CHECK_EQ(broken.progress("local:/A/c2") == nullptr, true);
	CHECK_EQ(broken.progress("local:/A/c3") != nullptr, true);
	if (const ChapterProgress* bp1 = broken.progress("local:/A/c1"))
	{
		CHECK_EQ(bp1->page, 3);
		CHECK_EQ(bp1->pages, 10);
		CHECK_EQ(bp1->at, (int64_t)700);
		CHECK_EQ(bp1->hidden, false);	// a file without the column loads: its chapters are in the History
	}
	// the hidden column: a cleared chapter is out of the History, an unreadable value says nothing
	if (const ChapterProgress* bp3 = broken.progress("local:/A/c3")) CHECK_EQ(bp3->hidden, false);
	if (const ChapterProgress* bp4 = broken.progress("local:/A/c4"))
	{
		CHECK_EQ(bp4->hidden, true);
		CHECK_EQ(bp4->page, 2);
	}
	if (const ChapterProgress* bp5 = broken.progress("local:/A/c5")) CHECK_EQ(bp5->hidden, false);
	std::vector<ChapterProgress> bhist = broken.history(10);
	CHECK_EQ(bhist.size(), size_t(3));	// c5, c3 and c1: c4 was cleared

	// a progress.tsv written before the hidden column loads: its chapters are in the History
	std::string old = root + "/old";
	mkdir(old.c_str(), 0755);
	mkdir((old + "/manga").c_str(), 0755);
	{
		std::ofstream f(old + "/manga/progress.tsv");
		f << "# banana-player manga progress v1\n";
		f << "local:/A\tlocal:/A/c1\tOne\t3\t10\t0\t700\n";
	}
	MangaStore older;
	CHECK_EQ(older.load(old), true);
	CHECK_EQ(older.progress("local:/A/c1") != nullptr, true);
	if (const ChapterProgress* o1 = older.progress("local:/A/c1"))
	{
		CHECK_EQ(o1->page, 3);
		CHECK_EQ(o1->read, false);
		CHECK_EQ(o1->hidden, false);
	}
	CHECK_EQ(older.history(10).size(), size_t(1));

	// a folder that isn't there: an empty store, not a failure
	MangaStore none;
	CHECK_EQ(none.load(root + "/nothing"), true);
	CHECK_EQ(none.library().size(), size_t(0));
	CHECK_EQ(none.history(10).size(), size_t(0));
	CHECK_EQ(none.progress(p.chapterId) == nullptr, true);

	// the folders are gone again
	unlink((state + "/manga/library.tsv").c_str());
	unlink((state + "/manga/progress.tsv").c_str());
	rmdir((state + "/manga").c_str());
	rmdir(state.c_str());
	unlink((bad + "/manga/library.tsv").c_str());
	unlink((bad + "/manga/progress.tsv").c_str());
	rmdir((bad + "/manga").c_str());
	rmdir(bad.c_str());
	unlink((old + "/manga/progress.tsv").c_str());
	rmdir((old + "/manga").c_str());
	rmdir(old.c_str());
	rmdir(root.c_str());
}

// the two-speed scan over testMangaLocal's tree (M; full: scanMangaFolder's answer): listing opens nothing, filling
// gives the full scan's answer, and the index of what each file held makes a second listing whole with nothing opened
#define CHECK(x) CHECK_EQ((bool)(x), true)
static void testMangaLocalLazy(const std::string& M, const std::vector<LocalSeries>& full)
{
	auto find = [](const std::vector<LocalSeries>& v, const std::string& p) -> const LocalSeries* {
		for (const LocalSeries& s : v)
			if (s.path == p) return &s;
		return nullptr;
	};
	auto same = [&](const std::vector<LocalSeries>& a) {
		CHECK_EQ(a.size(), full.size());
		for (size_t i = 0; i < a.size() && i < full.size(); i++)
		{
			CHECK_EQ(a[i].path, full[i].path);
			CHECK_EQ(a[i].title, full[i].title);
			CHECK_EQ(a[i].cover, full[i].cover);
			CHECK_EQ(a[i].chapters.size(), full[i].chapters.size());
			for (size_t j = 0; j < a[i].chapters.size() && j < full[i].chapters.size(); j++)
			{
				CHECK_EQ(a[i].chapters[j].path, full[i].chapters[j].path);
				CHECK_EQ(a[i].chapters[j].number, full[i].chapters[j].number);
				CHECK_EQ(a[i].chapters[j].volume, full[i].chapters[j].volume);
				CHECK_EQ(a[i].chapters[j].pages, full[i].chapters[j].pages);
				CHECK(a[i].chapters[j].known);
			}
		}
	};

	// listed: no archive opened, so the names alone
	std::vector<LocalSeries> listed = listMangaFolder(M, nullptr);
	CHECK_EQ(listed.size(), full.size());
	if (const LocalSeries* s = find(listed, M + "/Meta"))
	{
		CHECK_EQ(s->title, std::string("Meta"));	// no ComicInfo read yet: the folder's name
		CHECK(!s->chapters.empty() && !s->chapters[0].known);
		if (!s->chapters.empty())
		{
			CHECK_EQ(s->chapters[0].pages, -1);
			CHECK_EQ(s->chapters[0].number, -1.0);
		}
		CHECK_EQ(s->cover, M + "/Meta/whatever.cbz#");	// its first page, by position
		CHECK(!seriesKnown(*s));
	}
	if (const LocalSeries* s = find(listed, M + "/Chaptered")) CHECK(seriesKnown(*s));	// folders are known by listing

	// the probe: one file a series, into the index
	ChapterMetaCache cache;
	int opened = 0;
	for (LocalSeries& s : listed) opened += fillMangaSeries(s, &cache, true);
	CHECK_EQ(opened, 3);	// Cbz Chapters' first, Loose 7, Meta's one
	if (const LocalSeries* s = find(listed, M + "/Meta")) CHECK_EQ(s->title, std::string("Test Series"));
	if (const LocalSeries* s = find(listed, M + "/Cbz Chapters"))
	{
		CHECK(!seriesKnown(*s));
		CHECK_EQ(s->title, std::string("Cbz Chapters"));	// one chapter's ComicInfo doesn't name the series
		CHECK_EQ(s->cover, M + "/Cbz Chapters/Vol.1 Ch.1.cbz#001.jpg");
	}
	// the rest: the full scan's answer
	for (LocalSeries& s : listed) opened += fillMangaSeries(s, &cache, false);
	CHECK_EQ(opened, 4);
	sortSeries(listed);
	same(listed);
	CHECK_EQ(cache.size(), (size_t)4);

	// listed again with the index: whole, nothing to open
	std::vector<LocalSeries> again = listMangaFolder(M, &cache);
	int more = 0;
	for (LocalSeries& s : again) more += fillMangaSeries(s, &cache, false);
	CHECK_EQ(more, 0);
	same(again);
	LocalSeries one;
	CHECK(listMangaSeries(M, M + "/Meta", &cache, one));
	CHECK(seriesKnown(one));
	CHECK_EQ(one.title, std::string("Test Series"));
	CHECK(!listMangaSeries(M, M + "/Junk", &cache, one));
	CHECK(!listMangaSeries(M, "/elsewhere/Meta", &cache, one));

	// a file changed (another mtime or size) isn't the one remembered
	ChapterFileMeta m;
	struct stat st;
	CHECK_EQ(stat((M + "/Meta/whatever.cbz").c_str(), &st), 0);
	CHECK(cache.get(M + "/Meta/whatever.cbz", (int64_t)st.st_size, (int64_t)st.st_mtime, m));
	CHECK_EQ(m.ciSeries, std::string("Test Series"));
	CHECK(!cache.get(M + "/Meta/whatever.cbz", (int64_t)st.st_size, (int64_t)st.st_mtime + 1, m));
	CHECK(!cache.get(M + "/Meta/whatever.cbz", (int64_t)st.st_size + 1, (int64_t)st.st_mtime, m));

	// the file: written and read back; a garbled line and a torn last line are skipped, the rest kept
	std::string file = M + "/../library-index.txt";
	unlink(file.c_str());
	ChapterMetaCache disk;
	CHECK(!disk.load(file));
	disk.put(M + "/odd\tname\\x.cbz", 5, 6, m);	// a tab and a backslash in a name survive the trip
	disk.put(M + "/Meta/whatever.cbz", (int64_t)st.st_size, (int64_t)st.st_mtime, m);
	CHECK(disk.save());
	ChapterMetaCache back;
	CHECK(back.load(file));
	CHECK_EQ(back.size(), (size_t)2);
	ChapterFileMeta b;
	CHECK(back.get(M + "/odd\tname\\x.cbz", 5, 6, b));
	CHECK_EQ(b.pages, m.pages);
	CHECK_EQ(b.firstPage, m.firstPage);
	CHECK_EQ(b.ciNumber, m.ciNumber);
	CHECK_EQ(b.ciVolume, m.ciVolume);
	CHECK_EQ(b.ciSeriesKey, m.ciSeriesKey);
	unlink(file.c_str());
	// a download's BPChapter survives the trip; a line written before it was kept (one field fewer) still reads
	{
		ChapterMetaCache withId;
		ChapterFileMeta d = m;
		d.ciChapterId = "src:mangadex:ch-7";
		withId.put("/x/a.cbz", 1, 2, d);
		ChapterMetaCache again;
		again.parse(withId.text());
		ChapterFileMeta g;
		CHECK(again.get("/x/a.cbz", 1, 2, g));
		CHECK_EQ(g.ciChapterId, std::string("src:mangadex:ch-7"));
		// the same line without its last field, its checksum made again as the old writer made it
		std::string t = withId.text();
		size_t ln = t.find('\n') + 1;
		std::string line = t.substr(ln, t.find('\n', ln) - ln);
		line = line.substr(0, line.rfind('\t'));	// the checksum off
		line = line.substr(0, line.rfind('\t'));	// and BPChapter
		uint32_t h = 2166136261u;
		for (unsigned char ch : line) h = (h ^ ch) * 16777619u;
		char sum[16];
		snprintf(sum, sizeof sum, "\t%08x", h);
		ChapterMetaCache old;
		old.parse("# bp manga files 1\n" + line + sum + "\n");
		ChapterFileMeta o;
		CHECK(old.get("/x/a.cbz", 1, 2, o));
		CHECK_EQ(o.ciChapterId, std::string());
		CHECK_EQ(o.ciSeriesKey, m.ciSeriesKey);
	}
	std::string text = cache.text();
	size_t first = text.find('\n') + 1;	// (past the header)
	std::string bad = text;
	bad[first + 3] = bad[first + 3] == 'x' ? 'y' : 'x';	// one byte of the first entry's path garbled
	bad.resize(bad.size() - 12);	// and the last line cut short
	ChapterMetaCache torn;
	torn.parse(bad);
	CHECK_EQ(torn.size(), (size_t)2);
	torn.parse("# bp manga files 1\nnot a line\n\t\t\t\n");
	CHECK_EQ(torn.size(), (size_t)2);

	// a whole scan that didn't see a file: it leaves; a file under another root stays
	cache.put("/elsewhere/a.cbz", 1, 1, m);
	cache.prune({M}, {M + "/Meta/whatever.cbz"});
	CHECK_EQ(cache.size(), (size_t)2);
	CHECK(cache.get("/elsewhere/a.cbz", 1, 1, m));
}

// the scanner over a real temporary tree: folders and CBZs the same bytes as tests/pages, so the fixture archives
// carry their ComicInfo (Series "Test Series", Number 3, Volume 1) into the checks
static void testMangaLocal()
{
	const std::string P = std::string(BP_TESTS_DIR) + "/pages/";
	auto bytes = [&](const std::string& p)
	{
		std::ifstream f(p, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	};
	const std::vector<uint8_t> jpg = bytes(P + "page.jpg"), cbz = bytes(P + "stored.cbz");
	auto mk = [&](const std::string& p) { CHECK_EQ(mkdir(p.c_str(), 0755), 0); };
	auto img = [&](const std::string& p)
	{
		std::ofstream w(p, std::ios::binary);
		w.write((const char*)jpg.data(), (std::streamsize)jpg.size());
	};
	auto arc = [&](const std::string& p)
	{
		std::ofstream w(p, std::ios::binary);
		w.write((const char*)cbz.data(), (std::streamsize)cbz.size());
	};

	char tpl[] = "/tmp/bp-mangalocal-XXXXXX";
	char* made = mkdtemp(tpl);
	CHECK_EQ(made != nullptr, true);
	if (!made) return;
	const std::string D = made, M = D + "/M";	// M is the one Manga folder being scanned

	mk(M);
	// a series folder with numbered chapter folders: the order is 1.5, 2, 10, not by name
	mk(M + "/Chaptered");
	mk(M + "/Chaptered/Chapter 1.5");
	mk(M + "/Chaptered/Chapter 2");
	mk(M + "/Chaptered/Chapter 10");
	img(M + "/Chaptered/Chapter 1.5/001.jpg");
	img(M + "/Chaptered/Chapter 2/001.jpg");
	img(M + "/Chaptered/Chapter 2/002.jpg");
	img(M + "/Chaptered/Chapter 10/001.jpg");
	// a series of CBZ chapters: (volume, number) order, and the title every ComicInfo agrees on
	mk(M + "/Cbz Chapters");
	arc(M + "/Cbz Chapters/Vol.1 Ch.3.cbz");
	arc(M + "/Cbz Chapters/Vol.1 Ch.1.cbz");
	// volume folders: the chapters are one level deeper, the volume comes from the folder that holds them
	mk(M + "/Volumes");
	mk(M + "/Volumes/Vol 2");
	mk(M + "/Volumes/Vol 2/Ch 5");
	mk(M + "/Volumes/Vol 1");
	mk(M + "/Volumes/Vol 1/Ch 9");
	img(M + "/Volumes/Vol 2/Ch 5/001.jpg");
	img(M + "/Volumes/Vol 1/Ch 9/001.jpg");
	// a loose folder of images: a one-chapter series named after the folder
	mk(M + "/Loose Images");
	img(M + "/Loose Images/001.jpg");
	img(M + "/Loose Images/002.jpg");
	img(M + "/Loose Images/003.jpg");
	// a loose CBZ in root: a one-chapter series; the name's number wins over ComicInfo's
	arc(M + "/Loose 7.cbz");
	std::ofstream(M + "/notes.txt") << "x";	// not manga, not a chapter: nothing to see
	// chapters without numbers read in natural order
	mk(M + "/NoNumbers");
	mk(M + "/NoNumbers/Prologue");
	mk(M + "/NoNumbers/Epilogue");
	img(M + "/NoNumbers/Prologue/001.jpg");
	img(M + "/NoNumbers/Epilogue/001.jpg");
	// an archive the name says nothing about: ComicInfo gives number, volume and the series title
	mk(M + "/Meta");
	arc(M + "/Meta/whatever.cbz");
	// what the scan must leave alone
	mk(M + "/Empty");
	mk(M + "/Junk");
	std::ofstream(M + "/Junk/notes.txt") << "x";
	mk(M + "/.Hidden");
	img(M + "/.Hidden/001.jpg");
	mk(M + "/__MACOSX");
	img(M + "/__MACOSX/001.jpg");

	// series sorted naturally by title; the three "Test Series" tie on their paths
	std::vector<LocalSeries> out = scanMangaFolder(M);
	CHECK_EQ(out.size(), (size_t)7);
	auto byPath = [&](const std::string& p) -> const LocalSeries*
	{
		for (const LocalSeries& s : out)
			if (s.path == p) return &s;
		return nullptr;
	};
	if (out.size() == 7)
	{
		CHECK_EQ(out[0].title, std::string("Chaptered"));
		CHECK_EQ(out[1].title, std::string("Loose Images"));
		CHECK_EQ(out[2].title, std::string("NoNumbers"));
		CHECK_EQ(out[3].title, std::string("Test Series"));
		CHECK_EQ(out[3].path, M + "/Cbz Chapters");
		CHECK_EQ(out[4].path, M + "/Loose 7.cbz");
		CHECK_EQ(out[5].path, M + "/Meta");
		CHECK_EQ(out[6].title, std::string("Volumes"));
	}

	if (const LocalSeries* s = byPath(M + "/Chaptered"))
	{
		CHECK_EQ(s->title, std::string("Chaptered"));
		CHECK_EQ(s->cover, M + "/Chaptered/Chapter 1.5/001.jpg");
		CHECK_EQ(s->chapters.size(), (size_t)3);
		if (s->chapters.size() == 3)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Chapter 1.5"));
			CHECK_EQ(s->chapters[0].number, 1.5);
			CHECK_EQ(s->chapters[0].pages, 1);
			CHECK_EQ(s->chapters[0].archive, false);
			CHECK_EQ(s->chapters[1].title, std::string("Chapter 2"));
			CHECK_EQ(s->chapters[1].number, 2.0);
			CHECK_EQ(s->chapters[1].pages, 2);
			CHECK_EQ(s->chapters[2].title, std::string("Chapter 10"));
			CHECK_EQ(s->chapters[2].number, 10.0);
			CHECK_EQ(s->chapters[2].path, M + "/Chaptered/Chapter 10");
		}
	}
	if (const LocalSeries* s = byPath(M + "/Cbz Chapters"))
	{
		CHECK_EQ(s->title, std::string("Test Series"));	// both chapters' ComicInfo say it
		CHECK_EQ(s->chapters.size(), (size_t)2);
		if (s->chapters.size() == 2)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Vol.1 Ch.1"));
			CHECK_EQ(s->chapters[0].number, 1.0);
			CHECK_EQ(s->chapters[0].volume, 1.0);
			CHECK_EQ(s->chapters[0].archive, true);
			CHECK_EQ(s->chapters[0].pages, 2);	// the fixture's two images, not its ComicInfo.xml
			CHECK_EQ(s->chapters[1].title, std::string("Vol.1 Ch.3"));
			CHECK_EQ(s->chapters[1].number, 3.0);
		}
		CHECK_EQ(s->cover, M + "/Cbz Chapters/Vol.1 Ch.1.cbz#001.jpg");
	}
	if (const LocalSeries* s = byPath(M + "/Volumes"))
	{
		CHECK_EQ(s->title, std::string("Volumes"));
		CHECK_EQ(s->chapters.size(), (size_t)2);
		if (s->chapters.size() == 2)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Ch 9"));	// Vol 1 first, whatever the numbers say
			CHECK_EQ(s->chapters[0].volume, 1.0);
			CHECK_EQ(s->chapters[0].number, 9.0);
			CHECK_EQ(s->chapters[0].path, M + "/Volumes/Vol 1/Ch 9");
			CHECK_EQ(s->chapters[1].title, std::string("Ch 5"));
			CHECK_EQ(s->chapters[1].volume, 2.0);
			CHECK_EQ(s->chapters[1].number, 5.0);
		}
		CHECK_EQ(s->cover, M + "/Volumes/Vol 1/Ch 9/001.jpg");
	}
	if (const LocalSeries* s = byPath(M + "/Loose Images"))
	{
		CHECK_EQ(s->title, std::string("Loose Images"));
		CHECK_EQ(s->chapters.size(), (size_t)1);
		if (s->chapters.size() == 1)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Loose Images"));
			CHECK_EQ(s->chapters[0].path, M + "/Loose Images");
			CHECK_EQ(s->chapters[0].number, -1.0);
			CHECK_EQ(s->chapters[0].pages, 3);
		}
		CHECK_EQ(s->cover, M + "/Loose Images/001.jpg");
	}
	if (const LocalSeries* s = byPath(M + "/NoNumbers"))
	{
		CHECK_EQ(s->chapters.size(), (size_t)2);
		if (s->chapters.size() == 2)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Epilogue"));	// natural order, no numbers to go on
			CHECK_EQ(s->chapters[0].number, -1.0);
			CHECK_EQ(s->chapters[1].title, std::string("Prologue"));
		}
	}
	if (const LocalSeries* s = byPath(M + "/Meta"))
	{
		CHECK_EQ(s->title, std::string("Test Series"));	// the ComicInfo of the only chapter
		CHECK_EQ(s->chapters.size(), (size_t)1);
		if (s->chapters.size() == 1)
		{
			CHECK_EQ(s->chapters[0].title, std::string("whatever"));	// the name without the extension
			CHECK_EQ(s->chapters[0].number, 3.0);	// from ComicInfo: the name carries none
			CHECK_EQ(s->chapters[0].volume, 1.0);
			CHECK_EQ(s->chapters[0].pages, 2);
			CHECK_EQ(s->chapters[0].path, M + "/Meta/whatever.cbz");
		}
		CHECK_EQ(s->cover, M + "/Meta/whatever.cbz#001.jpg");
	}
	if (const LocalSeries* s = byPath(M + "/Loose 7.cbz"))
	{
		CHECK_EQ(s->title, std::string("Test Series"));
		CHECK_EQ(s->chapters.size(), (size_t)1);
		if (s->chapters.size() == 1)
		{
			CHECK_EQ(s->chapters[0].title, std::string("Loose 7"));
			CHECK_EQ(s->chapters[0].number, 7.0);	// the name's number wins over ComicInfo's 3
			CHECK_EQ(s->chapters[0].archive, true);
			CHECK_EQ(s->chapters[0].pages, 2);
		}
	}
	CHECK_EQ(byPath(M + "/Empty"), nullptr);
	CHECK_EQ(byPath(M + "/Junk"), nullptr);
	CHECK_EQ(byPath(M + "/.Hidden"), nullptr);
	CHECK_EQ(byPath(M + "/__MACOSX"), nullptr);
	CHECK_EQ(scanMangaFolder(M + "/gone").size(), (size_t)0);
	CHECK_EQ(scanMangaFolder(M + "/Chaptered").size(), (size_t)3);	// a chapter folder scanned as a root: the chapters are one level up
	testMangaLocalLazy(M, out);

	// the places' Manga folders, each existing child folder once, nothing for a place without one
	mk(D + "/p1");
	mk(D + "/p1/Manga");
	img(D + "/p1/Manga/001.jpg");
	mk(D + "/p2");
	mk(D + "/p2/manga");
	mk(D + "/p3");
	mk(D + "/p4");
	std::ofstream(D + "/p4/Manga") << "not a folder";	// named Manga, but not a child folder
	CHECK_EQ(mangaRoots({D + "/p1", D + "/p2", D + "/p3", D + "/p4", D + "/gone"}),
		(std::vector<std::string>{D + "/p1/Manga", D + "/p2/manga"}));
	CHECK_EQ(mangaRoots({D + "/p1", D + "/p1/"}), (std::vector<std::string>{D + "/p1/Manga"}));	// no duplicates
	const std::vector<std::string> none;
	CHECK_EQ(mangaRoots(none), none);

	for (const std::string& f : {M + "/Loose 7.cbz", M + "/notes.txt", M + "/Chaptered/Chapter 1.5/001.jpg",
		M + "/Chaptered/Chapter 2/001.jpg", M + "/Chaptered/Chapter 2/002.jpg", M + "/Chaptered/Chapter 10/001.jpg",
		M + "/Cbz Chapters/Vol.1 Ch.3.cbz", M + "/Cbz Chapters/Vol.1 Ch.1.cbz",
		M + "/Volumes/Vol 2/Ch 5/001.jpg", M + "/Volumes/Vol 1/Ch 9/001.jpg",
		M + "/Loose Images/001.jpg", M + "/Loose Images/002.jpg", M + "/Loose Images/003.jpg",
		M + "/NoNumbers/Prologue/001.jpg", M + "/NoNumbers/Epilogue/001.jpg", M + "/Meta/whatever.cbz",
		M + "/Junk/notes.txt", M + "/.Hidden/001.jpg", M + "/__MACOSX/001.jpg",
		D + "/p1/Manga/001.jpg", D + "/p4/Manga"})
		unlink(f.c_str());
	for (const std::string& f : {M + "/Chaptered/Chapter 1.5", M + "/Chaptered/Chapter 2", M + "/Chaptered/Chapter 10",
		M + "/Chaptered", M + "/Cbz Chapters", M + "/Volumes/Vol 2/Ch 5", M + "/Volumes/Vol 2",
		M + "/Volumes/Vol 1/Ch 9", M + "/Volumes/Vol 1", M + "/Volumes", M + "/Loose Images", M + "/NoNumbers/Prologue",
		M + "/NoNumbers/Epilogue", M + "/NoNumbers", M + "/Meta", M + "/Empty", M + "/Junk", M + "/.Hidden",
		M + "/__MACOSX", M, D + "/p1/Manga", D + "/p1", D + "/p2/manga", D + "/p2", D + "/p3", D + "/p4", D})
		rmdir(f.c_str());
}

static void testMangaNetFolders()
{
	using Entry = NetEntry;
	auto dir = [](const std::string& name) { Entry e; e.name = name; e.dir = true; return e; };
	auto file = [](const std::string& name) { Entry e; e.name = name; e.dir = false; return e; };
	const std::string S = "bpnet://abcd/Share/Manga/Series";
	const std::string E = "bpnet://abcd/Share/Manga/Empty";

	// a series folder: chapter folders, archives, and its own pictures (ignored while there are chapters)
	std::vector<NetEntry> own = {
		dir("Chapter 10"), dir("Chapter 2"), dir("Chapter 1"), dir("Empty"),
		file("Vol.1 Ch.3.cbz"), file("whatever.zip"), file("notes.txt"), file(".hidden.jpg"), file("__MACOSX"),
		file("cover.jpg"),
	};
	NetMangaListing listing = netMangaListing(own);
	CHECK_EQ(listing.dirs, (std::vector<std::string>{"Chapter 1", "Chapter 2", "Chapter 10", "Empty"}));
	CHECK_EQ(listing.archives, (std::vector<std::string>{"Vol.1 Ch.3.cbz", "whatever.zip"}));
	CHECK_EQ(listing.images, (std::vector<std::string>{"cover.jpg"}));

	std::map<std::string, std::vector<NetEntry>> sub;
	sub[netJoin(S, "Chapter 1")] = {file("001.jpg")};
	sub[netJoin(S, "Chapter 2")] = {file("002.jpg"), file("001.jpg")};
	sub[netJoin(S, "Chapter 10")] = {file("010.jpg")};
	sub[netJoin(S, "Empty")] = {};
	NetMangaSeries series = netMangaSeriesFrom(S, "Series", own, sub);
	CHECK_EQ(series.title, std::string("Series"));
	CHECK_EQ(series.path, S);
	CHECK_EQ(series.chapters.size(), (size_t)5);
	if (series.chapters.size() == 5)
	{
		// no number on "whatever", so the order is natural, as the card's scan orders it
		CHECK_EQ(series.chapters[0].title, std::string("Chapter 1"));
		CHECK_EQ(series.chapters[0].path, netJoin(S, "Chapter 1"));
		CHECK_EQ(series.chapters[0].archive, false);
		CHECK_EQ(series.chapters[0].pages, 1);
		CHECK_EQ(series.chapters[1].title, std::string("Chapter 2"));
		CHECK_EQ(series.chapters[1].pages, 2);
		CHECK_EQ(series.chapters[2].title, std::string("Chapter 10"));
		CHECK_EQ(series.chapters[3].title, std::string("Vol.1 Ch.3"));
		CHECK_EQ(series.chapters[3].archive, true);
		CHECK_EQ(series.chapters[3].pages, -1);
		CHECK_EQ(series.chapters[4].title, std::string("whatever"));
	}

	// a folder of pictures alone: a one-chapter series named after the folder
	NetMangaSeries one = netMangaSeriesFrom(E, "Loose", {file("003.jpg"), file("001.jpg"), file("002.jpg")}, {});
	CHECK_EQ(one.chapters.size(), (size_t)1);
	if (one.chapters.size() == 1)
	{
		CHECK_EQ(one.chapters[0].title, std::string("Loose"));
		CHECK_EQ(one.chapters[0].path, E);
		CHECK_EQ(one.chapters[0].archive, false);
		CHECK_EQ(one.chapters[0].pages, 3);
	}

	// nothing to read: no pictures, no archive, and a child folder we couldn't list or that holds no pictures
	CHECK_EQ(netMangaSeriesFrom(E, "Empty", {file("notes.txt")}, {}).chapters.size(), (size_t)0);
	CHECK_EQ(netMangaSeriesFrom(E, "Empty", {dir("Volume 1")}, {}).chapters.size(), (size_t)0);
	std::map<std::string, std::vector<NetEntry>> deep;
	deep[netJoin(E, "Volume 1")] = {dir("Chapter 1")};
	// the design's network series is direct: a volume folder's children are not taken as chapters here
	CHECK_EQ(netMangaSeriesFrom(E, "Empty", {dir("Volume 1")}, deep).chapters.size(), (size_t)0);

	// an archive folder: its chapters by name, the archive's pages unknown until it is fetched
	NetMangaSeries arcs = netMangaSeriesFrom(E, "Archives", {file("Ch 2.cbz"), file("Ch 10.zip"), file("Ch 1.cbz")}, {});
	CHECK_EQ(arcs.chapters.size(), (size_t)3);
	if (arcs.chapters.size() == 3)
	{
		CHECK_EQ(arcs.chapters[0].title, std::string("Ch 1"));
		CHECK_EQ(arcs.chapters[1].title, std::string("Ch 2"));
		CHECK_EQ(arcs.chapters[2].title, std::string("Ch 10"));
		CHECK_EQ(arcs.chapters[2].archive, true);
	}

	// a numbered order (all chapters carry a number) goes by volume then number, as the card's scan does
	std::vector<NetEntry> numbered = {dir("Chapter 10"), dir("Chapter 2"), file("Vol.1 Ch.3.cbz"), file("Vol.2 Ch.1.cbz")};
	std::map<std::string, std::vector<NetEntry>> nsub;
	for (const std::string& d : {"Chapter 10", "Chapter 2"}) nsub[netJoin(E, d)] = {file("001.jpg")};
	NetMangaSeries ns = netMangaSeriesFrom(E, "Numbered", numbered, nsub);
	CHECK_EQ(ns.chapters.size(), (size_t)4);
	if (ns.chapters.size() == 4)
	{
		CHECK_EQ(ns.chapters[0].title, std::string("Chapter 2"));
		CHECK_EQ(ns.chapters[1].title, std::string("Chapter 10"));
		CHECK_EQ(ns.chapters[2].title, std::string("Vol.1 Ch.3"));
		CHECK_EQ(ns.chapters[3].title, std::string("Vol.2 Ch.1"));
	}
}

static void testComicInfo()
{
	ComicInfo c;
	// a typical file, as the downloads write it
	CHECK_EQ(parseComicInfo(R"(<?xml version="1.0"?>
<ComicInfo>
  <Series>Yotsuba</Series>
  <Number>3</Number>
  <Volume>1</Volume>
  <Title>Chapter Three</Title>
  <PageCount>2</PageCount>
  <Manga>YesAndRightToLeft</Manga>
</ComicInfo>
)", c), true);
	CHECK_EQ(c.series, std::string("Yotsuba"));
	CHECK_EQ(c.number, std::string("3"));
	CHECK_EQ(c.volume, 1);
	CHECK_EQ(c.title, std::string("Chapter Three"));
	CHECK_EQ(c.pageCount, 2);
	CHECK_EQ(c.rightToLeft, true);
	CHECK_EQ(c.summary, std::string(""));
	CHECK_EQ(c.sourceId, std::string(""));

	// entities, decimal and hex references (a multi-byte one, and an astral one), and the bad references
	CHECK_EQ(parseComicInfo(R"(<ComicInfo><Title>Tom &amp; Jerry &lt;3 &gt; &quot;q&quot; &apos;a&apos; &#65;&#x3042;&#x1F600;</Title>)"
	                        R"(<Summary>a&#0;b&#xD800;c&bogus;d&#;e</Summary><Writer>AT&T</Writer></ComicInfo>)", c), true);
	CHECK_EQ(c.title, std::string("Tom & Jerry <3 > \"q\" 'a' A\xE3\x81\x82\xF0\x9F\x98\x80"));
	CHECK_EQ(c.summary, std::string("abc&bogus;d&#;e"));	// NUL and a surrogate dropped; not references stay as written
	CHECK_EQ(c.writer, std::string("AT&T"));

	// CDATA is literal, and trimmed like text
	CHECK_EQ(parseComicInfo(R"(<ComicInfo><Summary>
  <![CDATA[a <b> & "c" &amp;]]>
</Summary></ComicInfo>)", c), true);
	CHECK_EQ(c.summary, std::string("a <b> & \"c\" &amp;"));

	// self-closing elements are empty; unknown elements are skipped with their children, which can't override a field
	CHECK_EQ(parseComicInfo(R"(<ComicInfo><Series>S</Series><Summary/><Title>top</Title>)"
	                        R"(<Pages><Page Image="0"/><Title>nested</Title></Pages><Writer>W</Writer></ComicInfo>)", c), true);
	CHECK_EQ(c.series, std::string("S"));
	CHECK_EQ(c.summary, std::string(""));
	CHECK_EQ(c.title, std::string("top"));
	CHECK_EQ(c.writer, std::string("W"));

	// the declaration, comments and attributes (a '>' inside a quoted value) are not content
	CHECK_EQ(parseComicInfo(R"(<?xml version="1.0" encoding="utf-8"?>
<!-- made by a tool, <Series>not this</Series> -->
<ComicInfo xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:note='x > y'>
<Series lang="en">Real</Series></ComicInfo>)", c), true);
	CHECK_EQ(c.series, std::string("Real"));

	// Manga: only YesAndRightToLeft turns the reading direction
	for (const char* v : {"Yes", "No", "Unknown"}) {
		CHECK_EQ(parseComicInfo(std::string("<ComicInfo><Manga>") + v + "</Manga></ComicInfo>", c), true);
		CHECK_EQ(c.rightToLeft, false);
	}
	CHECK_EQ(parseComicInfo("<ComicInfo><Manga> YesAndRightToLeft </Manga></ComicInfo>", c), true);
	CHECK_EQ(c.rightToLeft, true);

	// numbers that aren't whole stay unset
	CHECK_EQ(parseComicInfo("<ComicInfo><Volume>two</Volume><PageCount>1.5</PageCount></ComicInfo>", c), true);
	CHECK_EQ(c.volume, -1);
	CHECK_EQ(c.pageCount, -1);
	CHECK_EQ(parseComicInfo("<ComicInfo><Volume> 03 </Volume><PageCount/></ComicInfo>", c), true);
	CHECK_EQ(c.volume, 3);
	CHECK_EQ(c.pageCount, -1);

	// the Banana Player fields
	CHECK_EQ(parseComicInfo("<ComicInfo><BPSource>mangadex</BPSource><BPSeriesKey>abc-123</BPSeriesKey></ComicInfo>", c), true);
	CHECK_EQ(c.sourceId, std::string("mangadex"));
	CHECK_EQ(c.seriesKey, std::string("abc-123"));
	// BPChapter: the source chapter a download is a copy of (issue #15), written and read back
	{
		ComicInfo w;
		w.sourceId = "mangadex";
		w.seriesKey = "src:mangadex:abc-123";
		w.chapterId = "src:mangadex:ch-7";
		ComicInfo r;
		CHECK_EQ(parseComicInfo(writeComicInfo(w), r), true);
		CHECK_EQ(r.chapterId, std::string("src:mangadex:ch-7"));
		CHECK_EQ(r.seriesKey, std::string("src:mangadex:abc-123"));
	}

	// no ComicInfo element: false, and the struct is left as it was
	c = ComicInfo();
	c.series = "keep";
	CHECK_EQ(parseComicInfo("<Foo><Series>x</Series></Foo>", c), false);
	CHECK_EQ(parseComicInfo("", c), false);
	CHECK_EQ(c.series, std::string("keep"));

	// malformed and truncated input: false, and no crash or hang
	for (const char* bad : {"<ComicInfo><Series>x</Series>", "<ComicInfo><Series>x", "<ComicInfo", "<", "<ComicInfo>a < b</ComicInfo>",
	                        "<ComicInfo><!-- open", "<ComicInfo><![CDATA[ open", "<ComicInfo><?pi", "<ComicInfo></ComicInfo",
	                        "<ComicInfo><Series>x</Other></ComicInfo>", "<ComicInfo><Series a=></Series></ComicInfo>",
	                        "<ComicInfo><Series a=\"x></Series></ComicInfo>", "<ComicInfo/ >"}) {
		CHECK_EQ(parseComicInfo(bad, c), false);
	}
	std::string deep;
	for (int i = 0; i < 300; i++) deep += "<x>";
	CHECK_EQ(parseComicInfo(deep + "<ComicInfo></ComicInfo>", c), false);
	// the 1 MB cap refuses rather than reads
	CHECK_EQ(parseComicInfo("<ComicInfo>" + std::string((1 << 20) + 1, ' ') + "</ComicInfo>", c), false);

	// the round trip: a filled struct comes back as it was, an empty one as a default
	ComicInfo f;
	f.series = "Yotsuba & friends";
	f.title = "Tom \"T\" <x>";
	f.number = "10.5";
	f.summary = "line one\nline two";
	f.writer = "A. B";
	f.web = "https://example.com/?a=1&b=2";
	f.volume = 2;
	f.pageCount = 20;
	f.rightToLeft = true;
	f.sourceId = "mangadex";
	f.seriesKey = "abc-123";
	ComicInfo g;
	CHECK_EQ(parseComicInfo(writeComicInfo(f), g), true);
	CHECK_EQ(g.series, f.series);
	CHECK_EQ(g.title, f.title);
	CHECK_EQ(g.number, f.number);
	CHECK_EQ(g.summary, f.summary);
	CHECK_EQ(g.writer, f.writer);
	CHECK_EQ(g.web, f.web);
	CHECK_EQ(g.volume, f.volume);
	CHECK_EQ(g.pageCount, f.pageCount);
	CHECK_EQ(g.rightToLeft, f.rightToLeft);
	CHECK_EQ(g.sourceId, f.sourceId);
	CHECK_EQ(g.seriesKey, f.seriesKey);

	ComicInfo e;
	std::string ex = writeComicInfo(e);
	CHECK_EQ(ex.find("<Series>"), std::string::npos);
	CHECK_EQ(ex.find("<Manga>"), std::string::npos);
	CHECK_EQ(parseComicInfo(ex, g), true);
	CHECK_EQ(g.series, std::string(""));
	CHECK_EQ(g.volume, -1);
	CHECK_EQ(g.pageCount, -1);
	CHECK_EQ(g.rightToLeft, false);

	// escaping: & < > " in a title; control characters dropped, tab kept
	ComicInfo t;
	t.title = "A & B < C > D \"E\"";
	CHECK_EQ(writeComicInfo(t).find("<Title>A &amp; B &lt; C &gt; D &quot;E&quot;</Title>") != std::string::npos, true);
	t.title = "x\x01y\tz";
	CHECK_EQ(writeComicInfo(t).find("<Title>xy\tz</Title>") != std::string::npos, true);
}

static void testBands()
{
	// the layout: bands of the image's own rows, a short tail joined to the last
	BandLayout l{720, 20000};
	CHECK_EQ(l.count(), 10);
	CHECK_EQ(l.top(3), 3 * 2048);
	CHECK_EQ(l.rows(0), 2048);
	CHECK_EQ(l.rows(9), 20000 - 9 * 2048);
	int sum = 0;
	for (int b = 0; b < l.count(); b++) sum += l.rows(b);
	CHECK_EQ(sum, 20000);
	CHECK_EQ((BandLayout{720, 4096 + 100}.count()), 2);	// 100 rows are no band of their own
	CHECK_EQ((BandLayout{720, 4096 + 100}.rows(1)), 2148);
	CHECK_EQ((BandLayout{720, 4096 + 1024}.count()), 3);
	CHECK_EQ((BandLayout{720, 1000}.count()), 1);
	// which pages: over twice as tall as wide, and two bands at least
	CHECK_EQ(bandedPage(720, 20000), true);
	CHECK_EQ(bandedPage(720, 1440), false);
	CHECK_EQ(bandedPage(720, 3000), false);	// tall, but one band: the whole page is as cheap
	CHECK_EQ(bandedPage(720, 3072), true);
	CHECK_EQ(bandedPage(2000, 3072), false);
	CHECK_EQ(bandedPage(0, 0), false);
	// a band's decoded size: scaled to the decode width, never over the image's own
	int w = 0, h = 0;
	bandSize(l, 0, 640, w, h);
	CHECK_EQ(w, 640);
	CHECK_EQ(h, 1820);
	bandSize(l, 0, 2048, w, h);
	CHECK_EQ(w, 720);
	CHECK_EQ(h, 2048);
	// the bands a view needs: the page drawn 640 wide is 17778 tall, a band 1820.4; the view 480 tall
	double ph = 20000 * 640.0 / 720;
	// at the page's top: band 0 in view, band 1 not within two screens below
	CHECK_EQ(bandsNeeded(l, 0, ph, 480, 480, 960) == (std::vector<int>{0}), true);
	// 1000 px down: band 0 still in view; band 1 starts 820 px under the view's top, within the margin
	CHECK_EQ(bandsNeeded(l, -1000, ph, 480, 480, 960) == (std::vector<int>{0, 1}), true);
	// across a seam: both in view, top to bottom, and nothing else
	CHECK_EQ(bandsNeeded(l, -1700, ph, 480, 0, 0) == (std::vector<int>{0, 1}), true);
	// just past it: the band above is within a screen, after the one in view
	CHECK_EQ(bandsNeeded(l, -1900, ph, 480, 480, 960) == (std::vector<int>{1, 0}), true);
	CHECK_EQ(bandsNeeded(l, -1900, ph, 480, 0, 0) == (std::vector<int>{1}), true);
	// in view, then under (nearest first), then over
	CHECK_EQ(bandsNeeded(l, -3600, ph, 480, 5000, 5000) == (std::vector<int>{1, 2, 3, 4, 0}), true);
	// a page far under or over the view needs none
	CHECK_EQ(bandsNeeded(l, 5000, ph, 480, 480, 960).empty(), true);
	CHECK_EQ(bandsNeeded(l, -ph - 600, ph, 480, 480, 960).empty(), true);
	// the page after, its top a screen under the view: its first band is ready before it is reached
	CHECK_EQ(bandsNeeded(l, 900, ph, 480, 480, 960) == (std::vector<int>{0}), true);
	// keys: a whole page is its index; a band's key gives both back
	CHECK_EQ(bandKey(7, -1), 7);
	CHECK_EQ(keyPage(7), 7);
	CHECK_EQ(keyBand(7), -1);
	int k = bandKey(1234, 31);
	CHECK_EQ(k != 1234, true);
	CHECK_EQ(keyPage(k), 1234);
	CHECK_EQ(keyBand(k), 31);

	// a band decoded alone is the whole decode's rows: a 64 x 5000 PNG, each row its own colour
	{
		const int W = 64, H = 5000;
		std::vector<unsigned char> px((size_t)W * H * 4);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
			{
				unsigned char* p = &px[((size_t)y * W + x) * 4];
				p[0] = (unsigned char)(y & 255); p[1] = (unsigned char)(y >> 8); p[2] = (unsigned char)x; p[3] = 255;
			}
		std::string path = "/tmp/bp-test-band.png";
		CHECK_EQ(savePng(path, W, H, px.data()), true);
		std::vector<uint8_t> bytes;
		std::string err;
		CHECK_EQ(readPageFile(path, bytes, err), true);
		BandLayout pl{W, H};
		CHECK_EQ(pl.count(), 2);
		PageImage b1 = decodeBand(bytes.data(), bytes.size(), 0, pl.top(1), pl.rows(1));
		CHECK_EQ(b1.ok(), true);
		CHECK_EQ(b1.srcW, W);
		CHECK_EQ(b1.srcH, H);
		CHECK_EQ(b1.w, W);
		CHECK_EQ(b1.h, H - 2048);
		CHECK_EQ(b1.ok() && std::memcmp(b1.rgba.data(), &px[(size_t)2048 * W * 4], b1.rgba.size()) == 0, true);
		// rows past the end are cut; a band outside the picture is an error
		PageImage tail = decodeBand(bytes.data(), bytes.size(), 0, 4990, 2048);
		CHECK_EQ(tail.ok(), true);
		CHECK_EQ(tail.h, 10);
		CHECK_EQ(decodeBand(bytes.data(), bytes.size(), 0, 5000, 10).ok(), false);
		// scaled to the decode width
		PageImage half = decodeBand(bytes.data(), bytes.size(), 32, 0, 2048);
		CHECK_EQ(half.ok(), true);
		CHECK_EQ(half.w, 32);
		CHECK_EQ(half.h, 1024);
		// a cut file fails (the reader then tries the page whole)
		CHECK_EQ(decodeBand(bytes.data(), bytes.size() / 2, 0, 2048, 2048).ok(), false);
		remove(path.c_str());
	}
	// a JPEG's band against the whole decode (two decoders: equal within a few levels)
	{
		const std::string path = std::string(BP_TESTS_DIR) + "/pages/page.jpg";
		std::vector<uint8_t> bytes;
		std::string err;
		CHECK_EQ(readPageFile(path, bytes, err), true);
		PageImage whole = decodePage(bytes.data(), bytes.size(), 0);
		PageImage band = decodeBand(bytes.data(), bytes.size(), 0, 50, 70);
		CHECK_EQ(band.ok(), true);
		CHECK_EQ(band.w, 120);
		CHECK_EQ(band.h, 70);
		CHECK_EQ(band.srcH, 180);
		long long diff = 0;
		if (band.ok() && whole.ok())
			for (size_t i = 0; i < band.rgba.size(); i++)
				diff += std::abs((int)band.rgba[i] - (int)whole.rgba[(size_t)50 * 120 * 4 + i]);
		CHECK_EQ(band.ok() && diff / (long long)band.rgba.size() < 4, true);
		// no band decoder for the other formats, nor for a damaged file
		std::vector<uint8_t> webp;
		CHECK_EQ(readPageFile(std::string(BP_TESTS_DIR) + "/pages/page.webp", webp, err), true);
		CHECK_EQ(decodeBand(webp.data(), webp.size(), 0, 0, 100).ok(), false);
		std::vector<uint8_t> cut;
		CHECK_EQ(readPageFile(std::string(BP_TESTS_DIR) + "/pages/truncated.jpg", cut, err), true);
		CHECK_EQ(decodeBand(cut.data(), cut.size(), 0, 0, 100).ok(), false);
	}
}

static void testPageDecode()
{
	const std::string pages = std::string(BP_TESTS_DIR) + "/pages/";
	auto readBytes = [](const std::string& path) {
		std::ifstream in(path, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	};

	// a page's own size, the panel's width and the 2x cap, for each still format the fixtures carry
	for (const char* name : {"page.jpg", "page.png", "page.webp"})
	{
		const std::string path = pages + name;
		PageImage at60 = decodePageFile(path, 60);
		CHECK_EQ(at60.ok(), true);
		CHECK_EQ(at60.srcW, 120);
		CHECK_EQ(at60.srcH, 180);
		CHECK_EQ(at60.w, 60);
		CHECK_EQ(at60.h, 90);
		CHECK_EQ(at60.rgba.size(), (size_t)60 * 90 * 4);

		PageImage own = decodePageFile(path, 0);
		CHECK_EQ(own.ok(), true);
		CHECK_EQ(own.w, 120);
		CHECK_EQ(own.h, 180);

		PageImage big = decodePageFile(path, 1000);
		CHECK_EQ(big.ok(), true);
		CHECK_EQ(big.w, 240);	// never over 2x the image's own width
		CHECK_EQ(big.h, 360);

		// the format comes from the bytes, not a name: a page out of an archive or a server has none
		std::vector<uint8_t> bytes = readBytes(path);
		PageImage fromBytes = decodePage(bytes.data(), bytes.size(), 60);
		CHECK_EQ(fromBytes.ok(), true);
		CHECK_EQ(fromBytes.w, 60);
		CHECK_EQ(fromBytes.h, 90);
	}

	// a cut PNG has no IEND: the decoder must refuse it rather than hand back half a page
	std::vector<uint8_t> pngBytes = readBytes(pages + "page.png");
	PageImage cutPng = decodePage(pngBytes.data(), pngBytes.size() / 2, 0);
	CHECK_EQ(cutPng.ok(), false);
	CHECK_EQ(cutPng.error.empty(), false);

	// solid 0x336699 RGB: no alpha in the file, so the decoder gives opaque pixels
	PageImage wide = decodePageFile(pages + "wide.png", 0);
	CHECK_EQ(wide.ok(), true);
	CHECK_EQ(wide.srcW, 64);
	CHECK_EQ(wide.srcH, 48);
	CHECK_EQ(wide.w, 64);
	CHECK_EQ(wide.h, 48);
	const uint8_t* wp = &wide.rgba[(10 * wide.w + 10) * 4];
	CHECK_EQ(std::abs((int)wp[0] - 0x33) <= 4, true);
	CHECK_EQ(std::abs((int)wp[1] - 0x66) <= 4, true);
	CHECK_EQ(std::abs((int)wp[2] - 0x99) <= 4, true);
	CHECK_EQ(wp[3], 255);

	// red at half alpha: a paletted PNG's transparency reaches the RGBA buffer
	PageImage alpha = decodePageFile(pages + "alpha.png", 0);
	CHECK_EQ(alpha.ok(), true);
	CHECK_EQ(alpha.w, 40);
	CHECK_EQ(alpha.h, 60);
	const uint8_t* ap = &alpha.rgba[(30 * alpha.w + 20) * 4];
	CHECK_EQ(std::abs((int)ap[0] - 255) <= 4, true);
	CHECK_EQ(std::abs((int)ap[3] - 128) <= 4, true);

	// maxH caps the height and shrinks the width with the aspect
	PageImage capped = decodePageFile(pages + "page.jpg", 120, 90);
	CHECK_EQ(capped.ok(), true);
	CHECK_EQ(capped.w, 60);
	CHECK_EQ(capped.h, 90);
	PageImage cappedOwn = decodePageFile(pages + "page.jpg", 0, 60);
	CHECK_EQ(cappedOwn.ok(), true);
	CHECK_EQ(cappedOwn.w, 40);
	CHECK_EQ(cappedOwn.h, 60);

	// an odd scaled size is rounded to at least one row and still has no stride padding
	PageImage oddSize = decodePageFile(pages + "wide.png", 33);
	CHECK_EQ(oddSize.ok(), true);
	CHECK_EQ(oddSize.w, 33);
	CHECK_EQ(oddSize.h, 25);
	CHECK_EQ(oddSize.rgba.size(), (size_t)33 * 25 * 4);

	// no input, no format, a cut file and a file that isn't there: an error, never a crash
	PageImage empty = decodePage(nullptr, 0, 0);
	CHECK_EQ(empty.ok(), false);
	CHECK_EQ(empty.error.empty(), false);
	const uint8_t junk[] = {0x00, 0x01, 0x02, 0x03};
	PageImage unknown = decodePage(junk, sizeof junk, 0);
	CHECK_EQ(unknown.ok(), false);
	CHECK_EQ(unknown.error.empty(), false);
	// an AVIF box with no picture in it exercises the container path's clean refusal
	const uint8_t fakeAvif[] = {0, 0, 0, 20, 'f', 't', 'y', 'p', 'a', 'v', 'i', 'f', 0, 0, 0, 0};
	PageImage avif = decodePage(fakeAvif, sizeof fakeAvif, 0);
	CHECK_EQ(avif.ok(), false);
	CHECK_EQ(avif.error.empty(), false);
	PageImage broken = decodePageFile(pages + "broken.jpg", 0);
	CHECK_EQ(broken.ok(), false);
	CHECK_EQ(broken.error.empty(), false);
	PageImage truncated = decodePageFile(pages + "truncated.jpg", 0);
	CHECK_EQ(truncated.ok(), false);
	CHECK_EQ(truncated.error.empty(), false);
	PageImage missing = decodePageFile(pages + "missing.jpg", 0);
	CHECK_EQ(missing.ok(), false);
	CHECK_EQ(missing.error.empty(), false);
}

static void testPageBook()
{
	const std::string B = std::string(BP_TESTS_DIR) + "/fixtures/books/";
	std::string err;
	// a CBZ goes through the same reader as before
	auto z = openPageBook(std::string(BP_TESTS_DIR) + "/pages/stored.cbz", err);
	CHECK_EQ(z != nullptr, true);
	if (z) CHECK_EQ(z->pages(), (std::vector<std::string>{"001.jpg", "002.png"}));
	CHECK_EQ(isPageBookName("a.CBZ"), true);
	CHECK_EQ(isPageBookName("a.txt"), false);
	CHECK_EQ(openPageBook(B + "nothing.cbr", err) == nullptr, true);

	// CBR (when this build has libarchive): pages sorted naturally, the junk and the xml left out, read in any order
	if (isPageBookName("a.cbr"))
	{
		auto r = openPageBook(B + "chapter.cbr", err);
		CHECK_EQ(r != nullptr, true);
		if (r)
		{
			CHECK_EQ(r->pages(), (std::vector<std::string>{"pages/1.png", "pages/2.png", "pages/10.png"}));
			// backwards (an archive opened again), forwards (going on), and the same page twice
			for (int i : {2, 0, 1, 1, 2})
			{
				PageImage img = bookPage(*r, i, 0);
				CHECK_EQ(img.ok(), true);
				if (!img.ok()) continue;
				CHECK_EQ(img.w * 10 + img.h, 46);
				const uint8_t want[3][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
				CHECK_EQ(img.rgba[0] == want[i][0] && img.rgba[1] == want[i][1] && img.rgba[2] == want[i][2], true);
			}
			std::string xml;
			CHECK_EQ(r->comicInfo(xml) && xml.find("<Number>7</Number>") != std::string::npos, true);
			std::vector<uint8_t> out;
			CHECK_EQ(r->read("missing.png", out), false);
			CHECK_EQ(stripBookExt("Ch 3.cbr"), std::string("Ch 3"));
		}
	}

	// PDF (when this build has pdfium): drawn at the width asked, its shape known before drawing
	if (isPageBookName("a.pdf"))
	{
		auto d = openPageBook(B + "two.pdf", err);
		CHECK_EQ(d != nullptr, true);
		if (d)
		{
			CHECK_EQ(d->rendered(), true);
			CHECK_EQ(d->pages().size(), (size_t)2);
			int w = 0, h = 0;
			CHECK_EQ(d->pageSize(1, w, h) && w == 300 && h == 200, true);
			PageImage a = bookPage(*d, 0, 100);
			CHECK_EQ(a.ok() && a.w == 100 && a.h == 150, true);
			if (a.ok()) CHECK_EQ(a.rgba[0] > 200 && a.rgba[1] < 40 && a.rgba[3] == 255, true);
			PageImage b = bookPage(*d, 1, 600, 600 * 100);	// the pixel cap: narrower, the shape kept
			CHECK_EQ(b.ok() && b.w * b.h <= 600 * 100 && std::abs(b.w * 2 - b.h * 3) <= 3, true);
			if (b.ok()) CHECK_EQ(b.rgba[1] > 200 && b.rgba[0] < 40, true);
			CHECK_EQ(bookPage(*d, 5, 100).ok(), false);
		}
		std::ofstream(B + "../../../build/notpdf.pdf") << "hello";
		CHECK_EQ(openPageBook(B + "../../../build/notpdf.pdf", err) == nullptr && !err.empty(), true);
	}
}

static void testTextDoc()
{
	TextDoc d;
	auto all = [&](TextDoc& t)
	{
		// every piece from the start, as the viewer walks down
		std::vector<std::string> out;
		for (size_t at = t.begin(); at < t.size();)
		{
			TextDoc::Seg s = t.segFrom(at);
			out.push_back(t.text(s));
			at = s.next;
		}
		return out;
	};
	CHECK_EQ(d.openBytes("one\r\ntwo\tx\n\nlast"), true);
	CHECK_EQ(d.encoding(), std::string("UTF-8"));
	CHECK_EQ(all(d), (std::vector<std::string>{"one", "two    x", "", "last"}));
	// around a place: the line holding it, and the one before
	TextDoc::Seg s = d.segAt(7);	// in "two"
	CHECK_EQ(d.text(s), std::string("two    x"));
	TextDoc::Seg b;
	CHECK_EQ(d.segBefore(s.from, b) && d.text(b) == "one", true);
	CHECK_EQ(d.segBefore(b.from, b), false);
	CHECK_EQ(d.segAt(d.size()).from, (size_t)12);

	// a line longer than SEG: pieces of SEG bytes at most, cut between characters, all of it there once
	std::string longLine;
	while (longLine.size() < TextDoc::SEG * 2 + 100) longLine += "ab\xC5\xA1\xC4\x8D ";
	CHECK_EQ(d.openBytes("first\n" + longLine + "\nend"), true);
	std::vector<std::string> pieces = all(d);
	CHECK_EQ(pieces.size(), (size_t)5);
	std::string joined = pieces[1] + pieces[2] + pieces[3];
	CHECK_EQ(joined == longLine, true);
	CHECK_EQ(pieces[1].size() <= TextDoc::SEG && pieces[2].size() <= TextDoc::SEG, true);
	// back from the line after it: its last piece, then the one before that
	TextDoc::Seg endSeg = d.segAt(d.size() - 1), p3, p2;
	CHECK_EQ(d.segBefore(endSeg.from, p3) && d.text(p3) == pieces[3], true);
	CHECK_EQ(d.segBefore(p3.from, p2) && d.text(p2) == pieces[2], true);
	CHECK_EQ(d.text(d.segAt(p2.from + 5)) == pieces[2], true);

	// UTF-16 with its BOM, both ways round
	std::string le = std::string("\xFF\xFE") + std::string("h\0i\0\n\0\x3E\x04\n\0z\0", 12);
	CHECK_EQ(d.openBytes(le), true);
	CHECK_EQ(d.encoding(), std::string("UTF-16LE"));
	CHECK_EQ(all(d), (std::vector<std::string>{"hi", "\xD0\xBE", "z"}));
	std::string be = std::string("\xFE\xFF") + std::string("\0h\0\n\x01\x0A\0\n\0z", 10);
	CHECK_EQ(d.openBytes(be), true);
	CHECK_EQ(all(d), (std::vector<std::string>{"h", "\xC4\x8A", "z"}));

	// a code page: read as the one chosen
	CHECK_EQ(d.openBytes("\xEF\xF0\xE8\xE2\xE5\xF2 \x9A"), true);
	CHECK_EQ(d.encoding() != "UTF-8", true);
	d.setEncoding("CP1251");
	CHECK_EQ(d.text(d.segAt(0)).substr(0, 12), std::string("\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"));
	d.setEncoding("CP1250");
	CHECK_EQ(d.text(d.segAt(0)).substr(d.text(d.segAt(0)).size() - 2), std::string("\xC5\xA1"));
	CHECK_EQ(d.openBytes(""), true);
	CHECK_EQ(d.size(), (size_t)0);

	// wrapping: words go down whole, a word too long for a row breaks inside it, spaces hang at the end
	auto one = [](uint32_t, size_t) { return 1; };
	CHECK_EQ(wrapRows("hello world foo", 11, one), (std::vector<uint32_t>{0, 12}));
	CHECK_EQ(wrapRows("abcdefghij", 4, one), (std::vector<uint32_t>{0, 4, 8}));
	CHECK_EQ(wrapRows("", 10, one), (std::vector<uint32_t>{0}));
	CHECK_EQ(wrapRows("\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96", 2, one), (std::vector<uint32_t>{0, 6}));
}

static void testEpub()
{
	const std::string B = std::string(BP_TESTS_DIR) + "/fixtures/books/";
	CHECK_EQ(epubResolve("OEBPS/Text/c1.xhtml", "../Images/p%201.jpg#x"), std::string("OEBPS/Images/p 1.jpg"));
	CHECK_EQ(epubResolve("a/b.xhtml", "/root.png"), std::string("root.png"));

	// a comic: its pictures are its pages, in spine order (img and svg image alike)
	Epub c;
	CHECK_EQ(c.open(B + "comic.epub"), true);
	CHECK_EQ(c.pictureBook(), true);
	CHECK_EQ(c.pictures(), (std::vector<std::string>{"OEBPS/i/1.png", "OEBPS/i/2.png"}));
	std::string err;
	auto pb = openPageBook(B + "comic.epub", err);
	CHECK_EQ(pb != nullptr, true);
	if (pb)
	{
		PageImage img = bookPage(*pb, 1, 0);
		CHECK_EQ(img.ok() && img.rgba[2] == 255 && img.rgba[0] == 0, true);
	}
	// a novel is no comic: the reader says to open it from Files
	CHECK_EQ(openPageBook(B + "novel.epub", err) == nullptr && err.find("Files") != std::string::npos, true);

	// the covers: neither fixture declares one in its package, so the fallback — the first picture — is the
	// answer (comic.epub's first page, novel.epub's only inline picture). The declared kinds (EPUB 3's
	// properties="cover-image", EPUB 2's <meta name="cover">) are read from the package when it has them
	CHECK_EQ(c.coverImage(), std::string(""));
	// the package's own declaration, both ways, resolved against the package's place in the archive
	CHECK_EQ(epubCoverFromPackage(
		"<package><manifest>"
		"<item id=\"c1\" href=\"Text/c1.xhtml\" media-type=\"application/xhtml+xml\"/>"
		"<item id=\"cv\" href=\"Images/cov%65r.png\" media-type=\"image/png\" properties=\"cover-image\"/>"
		"</manifest></package>", "OEBPS/content.opf"), std::string("OEBPS/Images/cover.png"));
	CHECK_EQ(epubCoverFromPackage(
		"<package><metadata><meta name=\"cover\" content=\"the-cover\"/></metadata>"
		"<manifest>"
		"<item id=\"the-cover\" href=\"../Cover.jpeg\" media-type=\"image/jpeg\"/>"
		"</manifest></package>", "OEBPS/Text/p.opf"), std::string("OEBPS/Cover.jpeg"));
	// a package with none of it: nothing to find (the caller's fallback takes over)
	CHECK_EQ(epubCoverFromPackage("<package><manifest><item id=\"x\" href=\"a.xhtml\"/></manifest></package>", "p.opf"),
		std::string(""));

	// the one cover extractor (the dashboard's and the handheld's): each convention finds its picture, and a novel
	// the page-book route refuses still has its cover. Pixels decoded from the bytes tell which picture it was
	{
		struct Want { const char* file; uint8_t r, g, b; };
		const Want wants[] = {{"cover-meta.epub", 255, 0, 0}, {"cover-prop.epub", 0, 128, 0}, {"cover-guide.epub", 255, 255, 0},
			{"cover-first.epub", 128, 0, 128}};
		for (const Want& w : wants)
		{
			BookCover bc;
			CHECK_EQ(findBookCover(B + w.file, 240, bc), true);
			PageImage px = decodePage(bc.bytes.data(), bc.bytes.size(), 60);
			CHECK_EQ(px.ok(), true);
			if (px.ok()) CHECK_EQ(px.rgba[0] == w.r && px.rgba[1] == w.g && px.rgba[2] == w.b, true);
		}
		BookCover none;
		CHECK_EQ(findBookCover(B + "cover-none.epub", 240, none), false);
		CHECK_EQ(findBookCover(B + "comic.epub", 240, none), true);
		CHECK_EQ(findBookCover(B + "novel.epub", 240, none), true);
		if (isPageBookName("a.pdf"))
		{
			BookCover pdf;
			CHECK_EQ(findBookCover(B + "two.pdf", 120, pdf), true);
			CHECK_EQ(pdf.drawn.ok() && pdf.drawn.w == 120, true);
		}
	}

	Epub n;
	CHECK_EQ(n.open(B + "novel.epub"), true);
	CHECK_EQ(n.coverImage(), std::string(""));
	CHECK_EQ(n.title(), std::string("Fixture & Book"));
	CHECK_EQ(n.pictureBook(), false);
	CHECK_EQ(n.spine(), (std::vector<std::string>{"OEBPS/Text/c1.xhtml", "OEBPS/Text/c 2.xhtml"}));
	auto toc = n.toc();
	CHECK_EQ(toc.size(), (size_t)3);
	if (toc.size() == 3) CHECK_EQ(toc[1].title == "One A" && toc[1].depth == 1 && toc[2].doc == "OEBPS/Text/c 2.xhtml", true);

	// a chapter's blocks: headings, paragraphs with their bold and italic, a break, a rule, a picture, a list
	std::string x;
	CHECK_EQ(n.readText("OEBPS/Text/c1.xhtml", x), true);
	auto b = epubBlocks(x, "OEBPS/Text/c1.xhtml");
	std::vector<std::string> texts;
	for (auto& k : b) texts.push_back(k.text);
	CHECK_EQ(texts, (std::vector<std::string>{"Chapter One", "It was a dark and stormy night.", "Inner", "tail", "a", "b", " ",
		"pic", "\xE2\x80\xA2 item"}));
	if (b.size() == 9)
	{
		CHECK_EQ(b[0].kind == TextBlock::H1 && b[1].kind == TextBlock::Para && b[6].kind == TextBlock::Rule, true);
		CHECK_EQ(b[7].kind == TextBlock::Image && b[7].image == "OEBPS/Images/p.png", true);
		CHECK_EQ(b[1].spans.size(), (size_t)2);
		if (b[1].spans.size() == 2)
			CHECK_EQ(b[1].text.substr(b[1].spans[0].from, b[1].spans[0].to - b[1].spans[0].from) == "dark" &&
				b[1].spans[0].style == TextBlock::Italic && b[1].spans[1].style == TextBlock::Bold, true);
	}

	// the text viewer's walk over the whole book, both ways
	auto t = openEpubText(B + "novel.epub", err);
	CHECK_EQ(t != nullptr, true);
	if (!t) return;
	std::vector<std::string> fwd;
	std::vector<uint64_t> ids;
	for (uint64_t id = t->first(); id < t->end();)
	{
		TextBlock k;
		uint64_t next;
		if (!t->block(id, k, next)) break;
		fwd.push_back(k.text);
		ids.push_back(id);
		id = next;
	}
	CHECK_EQ(fwd.size(), (size_t)13);
	if (fwd.size() == 13) CHECK_EQ(fwd[9] == "Two" && fwd[10] == "Quoted" && fwd[11] == "line 1" && fwd[12] == "  line 2", true);
	uint64_t at = t->end(), prev;
	size_t back = 0;
	while (t->before(at, prev)) { CHECK_EQ(back < ids.size() && prev == ids[ids.size() - 1 - back], true); at = prev; back++; }
	CHECK_EQ(back, ids.size());
	CHECK_EQ(t->contents().size(), (size_t)3);
	CHECK_EQ(t->snap(t->at(0.99)) >= ids[9], true);
	CHECK_EQ(t->fraction(ids[0]), 0.0);
	std::vector<uint8_t> pic;
	CHECK_EQ(t->image("OEBPS/Images/p.png", pic) && pic.size() > 8, true);
}

static void testMangaWithin()
{
	// Vertical scroll's place inside a tall page (a PDF's) is kept with the chapter and read back
	char tmpl[] = "/tmp/bp-within-XXXXXX";
	std::string dir = mkdtemp(tmpl);
	{
		MangaStore m;
		m.load(dir);
		ChapterProgress cp;
		cp.seriesId = "local:/m/a.pdf";
		cp.chapterId = "/m/a.pdf";
		cp.page = 2;
		cp.pages = 9;
		cp.within = 0.625f;
		m.setProgress(cp, true);
		CHECK_EQ(m.save(), true);
	}
	MangaStore m;
	m.load(dir);
	const ChapterProgress* p = m.progress("/m/a.pdf");
	CHECK_EQ(p && p->page == 2 && std::fabs(p->within - 0.625f) < 0.001f, true);
	// the Strip: the middle of the view a share into the page, and back
	Strip st;
	st.setView(100, 200);
	st.setPages(3, 4.0);	// pages 400 tall
	st.scrollToWithin(1, 0.5);
	CHECK_EQ(st.currentPage(), 1);
	CHECK_EQ(std::fabs(st.within() - 0.5) < 0.01, true);
	removeTree(dir);
}

static void testHistoryPerKind()
{
	// Recent keeps 100 of each kind: books read don't push the films out, nor songs the books
	PlayHistory h;
	for (int i = 0; i < 105; i++) h.add("/m/v" + std::to_string(i) + ".mkv");
	for (int i = 0; i < 105; i++) h.add("/m/b" + std::to_string(i) + ".epub");
	for (int i = 0; i < 5; i++) h.add("/m/s" + std::to_string(i) + ".mp3");
	size_t v = 0, b = 0, s = 0;
	for (auto& p : h.items()) { int k = PlayHistory::kindOf(p); (k == 0 ? v : k == 1 ? s : b)++; }
	CHECK_EQ(v, (size_t)100);
	CHECK_EQ(b, (size_t)100);
	CHECK_EQ(s, (size_t)5);
	CHECK_EQ(h.items().front(), std::string("/m/s4.mp3"));	// still newest first, across kinds
	CHECK_EQ(std::find(h.items().begin(), h.items().end(), "/m/v4.mkv") == h.items().end(), true);	// the oldest videos went
	PlayHistory again;
	again.parse(h.serialize());
	CHECK_EQ(again.items().size(), (size_t)205);
}

static void testStorage()
{
	// the names follow BananaOS's mounts: /data by the device under it, the second slot always a card
	CHECK_EQ(storageLabel("/data", "SD"), "SD card 1");
	CHECK_EQ(storageLabel("/data", "MMC"), "Internal storage");
	CHECK_EQ(storageLabel("/data", ""), "Internal storage");
	CHECK_EQ(storageLabel("/run/sd2", "SD"), "SD card 2");
	CHECK_EQ(storageLabel("/run/sd1", "SD"), "SD card 1");
	// a folder among the places says the storage it is on
	{
		std::vector<BrowseRoot> roots = {{"Videos", "/data/roms/videos"}, {"Internal storage", "/data", true}, {"SD card 2", "/run/sd2", true}};
		CHECK_EQ(placeWhere(roots, roots[0]), "Internal storage / roms / videos");
		CHECK_EQ(placeWhere(roots, {"Films", "/run/sd2/Films"}), "SD card 2 / Films");
		CHECK_EQ(placeWhere(roots, {"Home", "/Users/x"}), "/Users/x");
		CHECK_EQ(placeWhere(roots, {"Data 2", "/data2/x"}), "/data2/x");	// (a name that only starts the same)
	}
	// sizes as a card's box says them
	CHECK_EQ(capacityWords(64000000000ull), "64 GB");
	CHECK_EQ(capacityWords(7400000000ull), "7.4 GB");
	CHECK_EQ(capacityWords(512000000ull), "512 MB");
	CHECK_EQ(capacityWords(999900000ull), "1.0 GB");
	CHECK_EQ(capacityWords(0), "0 B");
	// the row's words, the bar's share, and DANGER when little is left
	Capacity c = capacityOf(21000000000ull, 64000000000ull);
	CHECK(c.known && !c.full);
	CHECK_EQ(c.free, "21 GB free");
	CHECK_EQ(c.detail, "43 GB used of 64 GB");
	CHECK(c.used > 0.67 && c.used < 0.68);
	CHECK(capacityOf(6000000000ull, 64000000000ull).full);	// under a tenth
	CHECK(!capacityOf(6500000000ull, 64000000000ull).full);
	CHECK(capacityOf(900000000ull, 4000000000ull).full);	// under 1 GB
	Capacity full = capacityOf(0, 64000000000ull);
	CHECK(full.full && full.used == 1.0);
	CHECK_EQ(full.free, "0 B free");
	CHECK_EQ(capacityOf(99, 10).used, 0.0);	// (more free than there is: clamped)
	CHECK(!capacityOf(5, 0).known);	// nothing read
	CHECK_EQ(capacityOf(5, 0).free, "");
	CHECK_EQ(c.freeBytes, 21000000000ull);
	CHECK_EQ(capacityOf(99, 10).freeBytes, 10ull);

	// what is mounted where a path is: the deepest mount that holds it, the newest of two at one place
	const std::string mounts =
		"/dev/root / ext4 rw,relatime 0 0\n"
		"/dev/mmcblk1p4 /data exfat rw,noatime,errors=remount-ro 0 0\n"
		"/dev/mmcblk2p1 /run/sd2 vfat ro,relatime 0 0\n"
		"/dev/sda1 /run/my\\040disk ntfs3 rw 0 0\n"
		"tmpfs /run tmpfs rw 0 0\n"
		"/dev/mmcblk2p1 /run/sd2 exfat rw 0 0\n";
	MountFacts data = mountFactsFrom(mounts, "/data/roms/videos");
	CHECK(data.found && !data.readOnly);
	CHECK_EQ(data.fs, "exfat");
	CHECK_EQ(mountFactsFrom(mounts, "/data").fs, "exfat");
	CHECK_EQ(mountFactsFrom(mounts, "/database").fs, "ext4");	// (a name that only starts the same)
	CHECK_EQ(mountFactsFrom(mounts, "/run/sd2").fs, "exfat");	// the later mount there
	CHECK(!mountFactsFrom(mounts, "/run/sd2").readOnly);
	CHECK_EQ(mountFactsFrom(mounts, "/run/my disk/a").fs, "ntfs3");
	CHECK(mountFactsFrom("/dev/a /c vfat ro,relatime 0 0\n", "/c/x").readOnly);
	CHECK(!mountFactsFrom("", "/c").found);
	CHECK(!mountFactsFrom("garbage\n", "/c").found);
	CHECK_EQ(fsLabel("exfat"), "exFAT");
	CHECK_EQ(fsLabel("vfat"), "FAT32");
	CHECK_EQ(fsLabel("ext4"), "ext4");
	CHECK_EQ(fsLabel(""), "");

	// what fills a storage: the kinds with files, then Other for the used room none of them accounts for
	std::vector<KindUse> uses = {{"Videos", "video", "videos", 31000000000ull, 42}, {"Music", "song", "songs", 4200000000ull, 1},
		{"Books", "book", "books", 0, 0}};
	std::vector<StorageKind> fill = storageFill(43000000000ull, 64000000000ull, uses);
	CHECK_EQ(fill.size(), (size_t)3);
	CHECK_EQ(fill[0].name, "Videos");
	CHECK_EQ(fill[0].count, "42 videos");
	CHECK_EQ(fill[0].size, "31 GB");
	CHECK_EQ(fill[1].count, "1 song");
	CHECK_EQ(fill[2].name, "Other");
	CHECK(fill[2].other && fill[2].count.empty());
	CHECK_EQ(fill[2].size, "7.8 GB");
	double shares = 0;
	for (auto& k : fill) shares += k.share;
	CHECK(std::fabs(shares - 43.0 / 64.0) < 1e-9);	// together: what is used, no more
	// the library says more than is used (files changed since it was read): never past what is used, and no Other
	fill = storageFill(10000000000ull, 64000000000ull, uses);
	CHECK_EQ(fill.size(), (size_t)2);
	CHECK_EQ(fill[0].size, "10 GB");
	CHECK_EQ(fill[1].size, "0 B");
	CHECK(storageFill(5, 0, uses).empty());
	CHECK_EQ(storageFill(1000000000ull, 64000000000ull, {}).size(), (size_t)1);	// nothing known: all of it Other
}

static void testPathMoved()
{
	std::string n;
	CHECK_EQ(movedPath("/a/b", "/a/b", "/a/c", n) && n == "/a/c", true);
	CHECK_EQ(movedPath("/a/b/x.mp3", "/a/b", "/run/sd2/b", n) && n == "/run/sd2/b/x.mp3", true);
	CHECK_EQ(movedPath("/a/bc/x.mp3", "/a/b", "/a/c", n), false);	// a name that only starts the same
	CHECK_EQ(movedPath("/a", "/a/b", "/a/c", n), false);
	// Recent and the places kept follow a folder renamed, and what's inside it
	PlayHistory h;
	h.add("/m/Album/01.mp3");
	h.add("/m/Other.mp4");
	CHECK_EQ(h.moved("/m/Album", "/m/Best Album"), true);
	CHECK_EQ(h.items()[1], std::string("/m/Best Album/01.mp3"));
	CHECK_EQ(h.moved("/m/Nothing", "/m/Else"), false);
	ResumeStore r;
	ResumeEntry e;
	e.path = "/m/Other.mp4";
	e.position = 30;
	r.put(e);
	CHECK_EQ(r.moved("/m/Other.mp4", "/m/Film.mp4") && r.find("/m/Film.mp4") && r.find("/m/Film.mp4")->position == 30, true);
	CHECK_EQ(r.find("/m/Other.mp4") == nullptr, true);
}

static void testTrimCacheFolder()
{
	// the network chapters' cache: oldest first until it fits, never the one open
	char tmpl[] = "/tmp/bp-trim-XXXXXX";
	std::string dir = mkdtemp(tmpl);
	auto make = [&](const std::string& name, int bytes, time_t at) {
		std::string d = dir + "/" + name;
		mkdir(d.c_str(), 0755);
		FILE* f = fopen((d + "/p.jpg").c_str(), "wb");
		std::string b(bytes, 'x');
		fwrite(b.data(), 1, b.size(), f);
		fclose(f);
		struct timeval tv[2] = {{at, 0}, {at, 0}};
		utimes(d.c_str(), tv);
	};
	make("old", 100, 1000);
	make("mid", 100, 2000);
	make("new", 100, 3000);
	CHECK_EQ(trimCacheFolder(dir, 1000), (uint64_t)300);	// fits: nothing goes
	CHECK_EQ(trimCacheFolder(dir, 150, dir + "/old/p.jpg"), (uint64_t)100);	// old is open: mid and new go
	struct stat st;
	CHECK_EQ(stat((dir + "/old").c_str(), &st) == 0 && stat((dir + "/mid").c_str(), &st) != 0, true);
	CHECK_EQ(trimCacheFolder(dir, 0), (uint64_t)0);
	CHECK_EQ(trimCacheFolder(dir + "/none", 0), (uint64_t)0);
	removeTree(dir);
}

static void testTextFind()
{
	TextDoc d;
	size_t at = 0;
	// any case for ASCII letters, the first after from (forward) or the last before to (back)
	CHECK_EQ(d.openBytes("Alpha beta\nGAMMA beta\ndelta"), true);
	CHECK_EQ(d.find("BETA", 0, d.size(), false, at) && at == 6, true);
	CHECK_EQ(d.find("beta", 7, d.size(), false, at) && at == 17, true);
	CHECK_EQ(d.find("beta", 0, d.size(), true, at) && at == 17, true);
	CHECK_EQ(d.find("gamma", 0, d.size(), false, at) && at == 11, true);
	CHECK_EQ(d.find("zeta", 0, d.size(), false, at), false);
	// UTF-16 (the query written in it) and a code page (the query through iconv)
	std::string le = std::string("\xFF\xFE") + std::string("a\0b\0\n\0C\0d\0", 10);
	CHECK_EQ(d.openBytes(le), true);
	CHECK_EQ(d.find("cd", d.begin(), d.size(), false, at) && at == 8, true);
	CHECK_EQ(d.openBytes("na\x9A" "e mesto"), true);
	d.setEncoding("CP1250");
	CHECK_EQ(d.find("\xC5\xA1" "e", 0, d.size(), false, at) && at == 2, true);

	// through a TXT's source: the block after the place, round past the end, and back
	char path[] = "/tmp/bp-find-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0) { failures++; return; }
	std::string body = "one apple\ntwo\nthree apple\nfour\n";
	if (write(fd, body.data(), body.size()) != (ssize_t)body.size()) failures++;
	close(fd);
	uint64_t found = 0;
	CHECK_EQ(findInFile(path, false, "", "APPLE", 0, false, found, {}, {}) && found == 14, true);	// past the place's own line
	CHECK_EQ(findInFile(path, false, "", "apple", 14, false, found, {}, {}) && found == 0, true);	// round past the end
	CHECK_EQ(findInFile(path, false, "", "apple", 14, true, found, {}, {}) && found == 0, true);
	CHECK_EQ(findInFile(path, false, "", "four", 0, true, found, {}, {}) && found == 26, true);	// back, round past the start
	CHECK_EQ(findInFile(path, false, "", "pear", 0, false, found, {}, {}), false);
	CHECK_EQ(findInFile(path, false, "", "apple", 0, false, found, [] { return true; }, {}), false);	// cancelled
	unlink(path);
	// an EPUB: the paragraph holding it, by chapter and block
	const std::string B = std::string(BP_TESTS_DIR) + "/fixtures/books/novel.epub";
	CHECK_EQ(findInFile(B, true, "", "QUOTED", 0, false, found, {}, {}) && found == ((1ull << 32) | 1), true);
	CHECK_EQ(findInFile(B, true, "", "stormy", (1ull << 32) | 1, false, found, {}, {}) && found == 1, true);	// round
	CHECK_EQ(findInFile(B, true, "", "stormy", 0, true, found, {}, {}) && found == 1, true);
	CHECK_EQ(findInFile(B, true, "", "nowhere", 0, false, found, {}, {}), false);
}

static void testMangaSkipsBooks()
{
	// the manga reader keeps to comics: an EPUB (a comic's or a novel's) and a TXT on the card are left to Files
	char dir[] = "/tmp/bp-mangabooks-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string d = dir;
	auto copy = [](const std::string& from, const std::string& to) {
		std::ifstream in(from, std::ios::binary);
		std::ofstream(to, std::ios::binary) << in.rdbuf();
	};
	copy(std::string(BP_TESTS_DIR) + "/pages/stored.cbz", d + "/One.cbz");
	copy(std::string(BP_TESTS_DIR) + "/fixtures/books/comic.epub", d + "/Two.epub");
	std::ofstream(d + "/Three.txt") << "words";
	auto found = scanMangaFolder(d);
	CHECK_EQ(found.size(), (size_t)1);
	if (!found.empty()) CHECK_EQ(found[0].path, d + "/One.cbz");
	for (const char* n : {"/One.cbz", "/Two.epub", "/Three.txt"}) unlink((d + n).c_str());
	rmdir(d.c_str());
}

static void testCbz()
{
	const std::string P = std::string(BP_TESTS_DIR) + "/pages/";
	auto file = [](const std::string& path)
	{
		std::ifstream f(path, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	};
	const std::vector<uint8_t> jpg = file(P + "page.jpg"), png = file(P + "page.png");
	std::vector<uint8_t> out;

	// the same three files, stored and deflated: pages() carries the two images in order, not the xml
	for (const char* a : {"stored.cbz", "deflated.cbz"})
	{
		Cbz z;
		CHECK_EQ(z.open(P + a), true);
		CHECK_EQ(z.isOpen(), true);
		CHECK_EQ(z.entries().size(), (size_t)3);
		CHECK_EQ(z.pages(), (std::vector<std::string>{"001.jpg", "002.png"}));
		CHECK_EQ(z.read("001.jpg", out) && out == jpg, true);
		CHECK_EQ(z.read("002.png", out) && out == png, true);
		CHECK_EQ(z.read("ComicInfo.xml", out)
			&& std::string(out.begin(), out.end()).find("<Series>Test Series</Series>") != std::string::npos, true);
		CHECK_EQ(z.read("003.jpg", out), false);	// a name that isn't in the archive
		CHECK_EQ(z.error().empty(), false);
		z.close();
		CHECK_EQ(z.isOpen(), false);
		CHECK_EQ(z.read("001.jpg", out), false);	// closed: nothing to read
	}

	// what the directory promises about each entry
	Cbz s;
	CHECK_EQ(s.open(P + "stored.cbz"), true);
	CHECK_EQ(s.entries()[0].name, std::string("001.jpg"));
	CHECK_EQ(s.entries()[0].method, (uint32_t)0);
	CHECK_EQ(s.entries()[0].packed, s.entries()[0].size);	// stored: nothing was compressed away
	CHECK_EQ(s.entries()[0].size, (uint64_t)jpg.size());
	Cbz d;
	CHECK_EQ(d.open(P + "deflated.cbz"), true);
	CHECK_EQ(d.entries()[0].method, (uint32_t)8);
	CHECK_EQ(d.entries()[0].size, (uint64_t)jpg.size());
	CHECK_EQ(d.entries()[0].packed < d.entries()[0].size, true);	// deflated: it really is smaller

	// the folder archive: its directory entry isn't listed, and the pages under it read in order
	Cbz n;
	CHECK_EQ(n.open(P + "nested.cbz"), true);
	CHECK_EQ(n.entries().size(), (size_t)3);
	CHECK_EQ(n.pages(), (std::vector<std::string>{"sub/002.png", "sub/010.jpg"}));
	CHECK_EQ(n.read("sub/010.jpg", out) && out == jpg, true);
	CHECK_EQ(n.read("sub/002.png", out) && out == png, true);
	CHECK_EQ(n.read("sub/", out), false);

	// not a zip at all, and a file that isn't there: open() says no with a reason
	Cbz z;
	CHECK_EQ(z.open(P + "page.jpg"), false);
	CHECK_EQ(z.error().empty(), false);
	CHECK_EQ(z.open(P + "gone.cbz"), false);
	CHECK_EQ(z.error().empty(), false);
	CHECK_EQ(z.isOpen(), false);

	// damaged copies, written into one temporary file the test removes again
	char tmpl[] = "/tmp/bp-cbz-test-XXXXXX";
	int tf = mkstemp(tmpl);
	CHECK_EQ(tf >= 0, true);
	::close(tf);
	const std::string tmp = tmpl;
	auto write = [&](const std::vector<uint8_t>& v)
	{
		std::ofstream w(tmp, std::ios::binary | std::ios::trunc);
		w.write((const char*)v.data(), (std::streamsize)v.size());
		CHECK_EQ(w.good(), true);
	};
	write({});	// empty: too short for even the end record
	CHECK_EQ(z.open(tmp), false);
	CHECK_EQ(z.error().empty(), false);
	const std::vector<uint8_t> deflated = file(P + "deflated.cbz");
	write(std::vector<uint8_t>(deflated.begin(), deflated.begin() + deflated.size() / 2));
	CHECK_EQ(z.open(tmp), false);	// cut in half: its central directory is gone

	// flip bytes in the middle of 001.jpg's compressed data: the archive still opens (the directory is intact),
	// reading that page fails on the CRC or the stream, and the rest of the archive still reads
	std::vector<uint8_t> broken = deflated;
	const CbzEntry& e0 = d.entries()[0];
	size_t lo = (size_t)e0.localOffset;	// the local header's own name and extra lengths, not the record's
	auto le16 = [&](size_t at) { return (size_t)broken[at] | ((size_t)broken[at + 1] << 8); };
	size_t data = lo + 30 + le16(lo + 26) + le16(lo + 28);
	for (size_t k = 0; k < 8; k++) broken[data + (size_t)(e0.packed / 2) + k] ^= 0xff;
	write(broken);
	d.close();
	CHECK_EQ(d.open(tmp), true);
	CHECK_EQ(d.read("001.jpg", out), false);
	CHECK_EQ(d.error().empty(), false);
	CHECK_EQ(d.read("002.png", out) && out == png, true);
	std::remove(tmp.c_str());
}

static bool near(double a, double b, double eps = 1e-6)
{
	return std::fabs(a - b) <= eps;
}

static void testStrip()
{
	// zoomed, a quick swipe across glides on as one down does (issue #8): the pan keeps going after the finger
	// lets go, within the column
	{
		Strip z;
		z.setView(400, 600);
		z.setPages(3);
		z.setZoom(2, 200, 300);
		double p0 = z.pan();
		z.touchDown(0);
		z.drag(0, 10, -40);	// a finger left: the column pans right (toward its right edge)
		z.drag(0, 20, -40);	// 4000 px/s across, nothing down
		double p1 = z.pan();
		CHECK_EQ(near(p1, p0 + 80), true);
		z.release(25);
		CHECK_EQ(z.moving(), true);
		z.step(3000);
		CHECK_EQ(z.moving(), false);
		CHECK_EQ(z.pan() > p1 + 1, true);
		CHECK_EQ(z.pan() <= 400 + 0.5, true);	// a column 800 wide in a view of 400 pans 400 at most
	}
	// layout: pages at the view's width, no gap, placeholders 1.5 x the width
	Strip s;
	s.setView(400, 600);
	s.setPages(3);
	CHECK_EQ(s.pageCount(), 3);
	CHECK_EQ(near(s.pageHeight(0), 600), true);
	CHECK_EQ(near(s.pageTop(0), 0), true);
	CHECK_EQ(near(s.pageTop(1), 600), true);
	CHECK_EQ(near(s.pageTop(2), 1200), true);
	CHECK_EQ(near(s.totalHeight(), 1800), true);
	CHECK_EQ(near(s.offset(), 0), true);
	CHECK_EQ(near(s.screenful(), 540), true);

	// a real size below the view changes nothing on screen
	s.setPageSize(2, 400, 800);	// page 2: 800 high, +200
	CHECK_EQ(near(s.pageHeight(2), 800), true);
	CHECK_EQ(near(s.offset(), 0), true);
	CHECK_EQ(near(s.totalHeight(), 2000), true);
	// a page at the view's top isn't above it: the top stays put as well
	s.setPageSize(0, 400, 400);	// page 0: 400 high, -200
	CHECK_EQ(near(s.pageHeight(0), 400), true);
	CHECK_EQ(near(s.offset(), 0), true);
	CHECK_EQ(near(s.pageTop(1), 400), true);
	CHECK_EQ(near(s.totalHeight(), 1800), true);

	// a page above the view moves the offset by its height change, so what is on screen keeps its place
	Strip above;
	above.setView(400, 600);
	above.setPages(3);	// 600 each: tops 0, 600, 1200
	above.scrollTo(900);	// 300 px into page 1
	CHECK_EQ(near(above.offset(), 900), true);
	above.setPageSize(0, 400, 400);	// page 0 shrinks by 200
	CHECK_EQ(near(above.offset(), 700), true);
	CHECK_EQ(near(above.pageTop(1), 400), true);
	CHECK_EQ(near(above.offset() - above.pageTop(1), 300), true);	// still 300 px into page 1
	above.setPageSize(0, 400, 800);	// grows back by 400
	CHECK_EQ(near(above.offset(), 1100), true);
	CHECK_EQ(near(above.offset() - above.pageTop(1), 300), true);

	// bad input is ignored: an index out of range, a zero width or height
	above.setPageSize(-1, 400, 400);
	above.setPageSize(3, 400, 400);
	above.setPageSize(1, 0, 400);
	above.setPageSize(1, 400, 0);
	CHECK_EQ(near(above.pageHeight(1), 600), true);
	CHECK_EQ(near(above.offset(), 1100), true);

	// clamping at both ends, and a column no taller than the view
	s.scrollTo(100000);
	CHECK_EQ(near(s.offset(), s.totalHeight() - 600), true);
	s.scrollBy(500);
	CHECK_EQ(near(s.offset(), 1200), true);
	s.scrollTo(-50);
	CHECK_EQ(near(s.offset(), 0), true);
	s.scrollBy(-500);
	CHECK_EQ(near(s.offset(), 0), true);

	Strip shortOne;
	shortOne.setView(400, 600);
	shortOne.setPages(1);	// 600: exactly the view, so it can't scroll
	shortOne.scrollTo(300);
	CHECK_EQ(near(shortOne.offset(), 0), true);
	CHECK_EQ(near(shortOne.totalHeight(), 600), true);
	shortOne.setPages(0);
	CHECK_EQ(shortOne.pageCount(), 0);
	CHECK_EQ(shortOne.offset(), 0.0);

	// visible and currentPage at the boundaries: a page occupying exactly one view
	Strip v;
	v.setView(400, 400);
	v.setPages(4, 1.0);	// 400 each: tops 0, 400, 800, 1200; total 1600
	CHECK_EQ(v.visible().first, 0);
	CHECK_EQ(v.visible().second, 0);
	CHECK_EQ(v.currentPage(), 0);
	v.scrollTo(400);
	CHECK_EQ(v.visible().first, 1);
	CHECK_EQ(v.visible().second, 1);
	CHECK_EQ(v.currentPage(), 1);
	// the middle exactly on a page's top belongs to the page below it
	v.scrollTo(200);	// view [200, 600): pages 0 and 1, middle 400
	CHECK_EQ(v.visible().first, 0);
	CHECK_EQ(v.visible().second, 1);
	CHECK_EQ(v.currentPage(), 1);
	v.scrollTo(1200);	// the end: page 2's bottom is the view's top
	CHECK_EQ(v.visible().first, 3);
	CHECK_EQ(v.visible().second, 3);
	CHECK_EQ(v.currentPage(), 3);
	v.setPages(1, 1.0);
	CHECK_EQ(v.visible().first, 0);
	CHECK_EQ(v.visible().second, 0);
	CHECK_EQ(v.currentPage(), 0);
	v.setPages(0);
	CHECK_EQ(v.visible().first, -1);
	CHECK_EQ(v.visible().second, -1);
	CHECK_EQ(v.currentPage(), -1);
	CHECK_EQ(v.wanted(2, 2).size(), (size_t)0);

	// wanted: visible first (top to bottom), then ahead in the direction of motion, then behind
	Strip w;
	w.setView(400, 400);
	w.setPages(10, 1.0);	// 400 each: total 4000, max offset 3600
	std::vector<int> ids = w.wanted(3, 2);	// no motion yet: ahead is down, and the list's start runs out
	CHECK_EQ(ids.size(), (size_t)4);
	for (int i = 0; i < 4; i++) CHECK_EQ(ids[i], i);
	w.scrollTo(2000);	// page 5, alone in the view, moving down
	CHECK_EQ(w.currentPage(), 5);
	ids = w.wanted(2, 2);
	CHECK_EQ(ids.size(), (size_t)5);
	CHECK_EQ(ids[0], 5);
	CHECK_EQ(ids[1], 6);
	CHECK_EQ(ids[2], 7);
	CHECK_EQ(ids[3], 4);
	CHECK_EQ(ids[4], 3);

	// moving up: ahead is the pages before the visible ones, behind the pages after
	w.scrollBy(-10);	// 1990: view [1990, 2390) holds pages 4 and 5
	CHECK_EQ(w.visible().first, 4);
	CHECK_EQ(w.visible().second, 5);
	ids = w.wanted(2, 2);
	CHECK_EQ(ids.size(), (size_t)6);
	CHECK_EQ(ids[0], 4);
	CHECK_EQ(ids[1], 5);
	CHECK_EQ(ids[2], 3);
	CHECK_EQ(ids[3], 2);
	CHECK_EQ(ids[4], 6);
	CHECK_EQ(ids[5], 7);

	// at the end and at the start there is nothing ahead on that side
	w.scrollTo(3600);
	ids = w.wanted(3, 2);
	CHECK_EQ(ids.size(), (size_t)3);
	CHECK_EQ(ids[0], 9);
	CHECK_EQ(ids[1], 8);
	CHECK_EQ(ids[2], 7);
	w.scrollTo(0);	// moving up, so ahead is up the column
	ids = w.wanted(3, 2);
	CHECK_EQ(ids.size(), (size_t)3);
	CHECK_EQ(ids[0], 0);
	CHECK_EQ(ids[1], 1);
	CHECK_EQ(ids[2], 2);
	// bounds far past both ends still list each page once
	w.scrollTo(2000);
	ids = w.wanted(99, 99);
	CHECK_EQ(ids.size(), (size_t)10);
	std::set<int> once(ids.begin(), ids.end());
	CHECK_EQ(once.size(), (size_t)10);

	// drag follows the finger 1:1 (dy > 0 is a finger moving down, so the offset falls), clamped
	Strip d;
	d.setView(400, 400);
	d.setPages(10, 1.0);
	d.scrollTo(1000);
	d.touchDown(0);
	d.drag(25, 10);
	CHECK_EQ(near(d.offset(), 975), true);
	d.drag(-25, 20);
	CHECK_EQ(near(d.offset(), 1000), true);
	d.release(30);	// the last drag went the other way, so that is the way it flings
	CHECK_EQ(d.moving(), true);
	CHECK_EQ(d.step(40), true);
	CHECK_EQ(d.offset() > 1000, true);

	// a drag past an end is clamped and leaves nothing to fling
	d.scrollTo(0);
	d.touchDown(0);
	d.drag(300, 10);
	d.drag(300, 20);
	CHECK_EQ(near(d.offset(), 0), true);
	d.release(30);
	CHECK_EQ(d.moving(), false);
	d.scrollTo(3600);	// the far end
	d.touchDown(0);
	d.drag(-300, 10);
	d.drag(-300, 20);
	CHECK_EQ(near(d.offset(), 3600), true);
	d.release(30);
	CHECK_EQ(d.moving(), false);

	// the fling's velocity comes from the last 100 ms: 100 px in 40 ms is 2500 px/s
	Strip f;
	f.setView(400, 1000);
	f.setPages(20, 2.5);	// 1000 high in a 400 wide view: total 20000, max offset 19000
	f.scrollTo(5000);
	f.touchDown(0);
	f.drag(-50, 20);
	f.drag(-50, 40);
	CHECK_EQ(near(f.offset(), 5100), true);
	f.release(50);
	CHECK_EQ(f.moving(), true);
	CHECK_EQ(f.step(375), true);	// 325 ms on: v0 * tau * (1 - e^-1)
	CHECK_EQ(near(f.offset(), 5100 + 2500 * 0.325 * (1 - std::exp(-1.0)), 1e-3), true);
	f.step(10000);
	CHECK_EQ(f.moving(), false);

	// a release after the finger rested for more than 100 ms has no velocity to fling with
	Strip hold;
	hold.setView(400, 400);
	hold.setPages(10, 1.0);
	hold.scrollTo(1000);
	hold.touchDown(0);
	hold.drag(-30, 20);
	hold.drag(-30, 40);
	hold.release(300);
	CHECK_EQ(hold.moving(), false);
	CHECK_EQ(near(hold.offset(), 1060), true);
	hold.step(400);
	CHECK_EQ(near(hold.offset(), 1060), true);

	// the velocity is capped at 6000 px/s (this flick would be 15000)
	Strip capStrip;
	capStrip.setView(400, 1000);
	capStrip.setPages(40, 2.5);
	capStrip.scrollTo(10000);
	capStrip.touchDown(0);
	capStrip.drag(-150, 10);
	capStrip.drag(-150, 20);
	capStrip.release(30);
	capStrip.step(355);	// 325 ms on
	CHECK_EQ(near(capStrip.offset(), 10300 + 6000 * 0.325 * (1 - std::exp(-1.0)), 1e-3), true);

	// the same fling stepped every 5 ms and every 50 ms ends on the same pixel
	Strip fast, slow;
	for (Strip* p : {&fast, &slow})
	{
		p->setView(400, 1000);
		p->setPages(20, 2.5);
		p->scrollTo(5000);
		p->touchDown(0);
		p->drag(-50, 20);
		p->drag(-50, 40);
		p->release(50);
	}
	int64_t t = 50;
	while (fast.step(t += 5)) {}
	int64_t u = 50;
	while (slow.step(u += 50)) {}
	CHECK_EQ(fast.moving(), false);
	CHECK_EQ(slow.moving(), false);
	CHECK_EQ(near(fast.offset(), slow.offset(), 1.0), true);
	// its whole travel: v0 * tau * (1 - 20 / v0), the speed it stops at
	CHECK_EQ(near(fast.offset(), 5100 + 2500 * 0.325 * (1 - 20.0 / 2500), 1e-3), true);

	// a fling into an end stops exactly on it, with its velocity gone
	Strip edge;
	edge.setView(400, 1000);
	edge.setPages(20, 2.5);
	edge.scrollTo(18500);
	edge.touchDown(0);
	edge.drag(-150, 10);	// 18650
	edge.drag(-150, 20);	// 18800, 15000 px/s capped to 6000
	edge.release(30);
	CHECK_EQ(edge.moving(), true);
	CHECK_EQ(edge.step(130), false);	// 100 ms on: ~516 px would pass the end
	CHECK_EQ(edge.moving(), false);
	CHECK_EQ(near(edge.offset(), 19000), true);
	CHECK_EQ(edge.step(500), false);	// nothing left to advance
	CHECK_EQ(near(edge.offset(), 19000), true);

	// animateTo: an ease-out cubic over the duration, exactly on target at its end
	Strip a;
	a.setView(400, 400);
	a.setPages(10, 1.0);
	a.scrollTo(1000);
	a.animateTo(1400, 0);
	CHECK_EQ(a.moving(), true);
	CHECK_EQ(a.step(0), true);
	CHECK_EQ(near(a.offset(), 1000), true);
	CHECK_EQ(a.step(90), true);	// half way: 1 - (1 - 0.5)^3 = 0.875
	CHECK_EQ(near(a.offset(), 1350), true);
	CHECK_EQ(a.step(180), false);
	CHECK_EQ(near(a.offset(), 1400), true);
	CHECK_EQ(a.moving(), false);
	CHECK_EQ(a.step(200), false);
	CHECK_EQ(near(a.offset(), 1400), true);

	// touchDown stops an animation where it is
	a.scrollTo(1000);
	a.animateTo(1800, 500);
	CHECK_EQ(a.step(590), true);
	double stoppedAt = a.offset();
	a.touchDown(600);
	CHECK_EQ(a.moving(), false);
	CHECK_EQ(a.step(700), false);
	CHECK_EQ(near(a.offset(), stoppedAt), true);

	// a zero duration and an out-of-range target: straight to the clamped end, not moving
	a.scrollTo(1000);
	a.animateTo(99999, 0, 0);
	CHECK_EQ(near(a.offset(), 3600), true);
	CHECK_EQ(a.moving(), false);

	// zoom: the column widens past the view, the content under the focus keeps its place, vertical drags still
	// scroll it and horizontal ones pan it across
	Strip z;
	z.setView(400, 600);
	z.setPages(3);	// 600 each: tops 0, 600, 1200
	CHECK_EQ(near(z.pageWidth(), 400), true);
	CHECK_EQ(z.pan(), 0.0);
	z.scrollTo(600);
	z.setZoom(2, 200, 300);
	CHECK_EQ(near(z.zoom(), 2), true);
	CHECK_EQ(near(z.pageWidth(), 800), true);
	CHECK_EQ(near(z.pageHeight(0), 1200), true);
	CHECK_EQ(near(z.offset(), 1500), true);	// (600 + 300) * 2 - 300
	CHECK_EQ(near(z.pan(), 200), true);		// (0 + 200) * 2 - 200
	z.drag(-100, 10);	// a finger up still walks down the column
	CHECK_EQ(near(z.offset(), 1600), true);
	z.drag(0, 20, 100);	// a finger right reveals what is left of it
	CHECK_EQ(near(z.pan(), 100), true);
	z.drag(0, 30, 1000);	// clamped at the view's left edge…
	CHECK_EQ(near(z.pan(), 0), true);
	z.drag(0, 40, -1000);	// …and at the page's far edge
	CHECK_EQ(near(z.pan(), 400), true);
	z.drag(0, 50, 400);	// back to its left edge
	CHECK_EQ(z.pan(), 0.0);
	// back to the fit: the column's middle is where it was, and there is nothing left to pan
	z.scrollTo(1500);
	z.setZoom(1, 200, 300);
	CHECK_EQ(near(z.zoom(), 1), true);
	CHECK_EQ(near(z.pageWidth(), 400), true);
	CHECK_EQ(near(z.offset(), 600), true);	// (1500 + 300) / 2 - 300
	CHECK_EQ(z.pan(), 0.0);
	z.setZoom(20, 200, 300);	// 800 % is the furthest the reader goes
	CHECK_EQ(near(z.zoom(), 8), true);
}

static void testLabels()
{
	Track a;
	a.type = TrackType::Audio;
	a.lang = "eng";
	a.codec = "ac3";
	a.channels = 6;
	CHECK_EQ(trackLabel(a, 1), std::string("English · AC3 5.1"));

	a.title = "Director's commentary";
	a.codec = "aac";
	a.channels = 2;
	CHECK_EQ(trackLabel(a, 2), std::string("English · AAC Stereo · Director's commentary"));

	Track s;
	s.type = TrackType::Sub;
	s.codec = "subrip";
	s.external = true;
	CHECK_EQ(trackLabel(s, 3), std::string("Track 3 · SRT · File"));

	s.lang = "jpn";
	s.title = "Japanese";	// says nothing the language doesn't
	s.codec = "hdmv_pgs_subtitle";
	s.external = false;
	s.forced = true;
	CHECK_EQ(trackLabel(s, 1), std::string("Japanese · PGS · Forced"));

	CHECK_EQ(languageName("ZH"), std::string("Chinese"));
	CHECK_EQ(languageName("und"), std::string(""));
	CHECK_EQ(languageName("tlh"), std::string("tlh"));
	CHECK_EQ(codecName("pcm_s16le"), std::string("PCM"));
	CHECK_EQ(codecName("h264"), std::string("H264"));
}

// mpv_node trees as mpv hands them out
struct NodeMap
{
	std::vector<std::string> keyStore;
	std::vector<char*> keys;
	std::vector<mpv_node> values;
	mpv_node_list list{};
	mpv_node node{};

	void str(const char* k, const char* v) { add(k).u.string = const_cast<char*>(v), values.back().format = MPV_FORMAT_STRING; }
	void i64(const char* k, int64_t v) { add(k).u.int64 = v, values.back().format = MPV_FORMAT_INT64; }
	void dbl(const char* k, double v) { add(k).u.double_ = v, values.back().format = MPV_FORMAT_DOUBLE; }
	void flag(const char* k, bool v) { add(k).u.flag = v, values.back().format = MPV_FORMAT_FLAG; }
	mpv_node& add(const char* k)
	{
		keyStore.push_back(k);
		values.push_back({});
		return values.back();
	}
	mpv_node* done()
	{
		keys.clear();
		for (auto& k : keyStore) keys.push_back(const_cast<char*>(k.c_str()));
		list.num = (int)values.size();
		list.values = values.data();
		list.keys = keys.data();
		node.format = MPV_FORMAT_NODE_MAP;
		node.u.list = &list;
		return &node;
	}
};

static void testTrackList()
{
	NodeMap v, a1, a2, s1;
	v.i64("id", 1); v.str("type", "video"); v.str("codec", "h264"); v.flag("selected", true);
	a1.i64("id", 1); a1.str("type", "audio"); a1.str("lang", "jpn"); a1.str("codec", "opus");
	a1.i64("demux-channel-count", 2); a1.flag("selected", true); a1.flag("default", true);
	a2.i64("id", 2); a2.str("type", "audio"); a2.str("lang", "eng"); a2.str("codec", "eac3"); a2.i64("demux-channel-count", 6);
	s1.i64("id", 1); s1.str("type", "sub"); s1.str("lang", "eng"); s1.str("codec", "ass"); s1.str("title", "Signs & Songs");
	s1.flag("forced", true);

	std::vector<mpv_node> items = {*v.done(), *a1.done(), *a2.done(), *s1.done()};
	mpv_node_list l{};
	l.num = (int)items.size();
	l.values = items.data();
	mpv_node arr{};
	arr.format = MPV_FORMAT_NODE_ARRAY;
	arr.u.list = &l;

	auto t = parseTrackList(&arr);
	CHECK_EQ(t.size(), (size_t)4);
	CHECK_EQ(t[0].type, TrackType::Video);
	CHECK_EQ(t[1].type, TrackType::Audio);
	CHECK_EQ(t[1].selected, true);
	CHECK_EQ(t[1].isDefault, true);
	CHECK_EQ(t[2].id, (int64_t)2);
	CHECK_EQ(t[2].channels, 6);
	CHECK_EQ(trackLabel(t[2], 2), std::string("English · E-AC3 5.1"));
	CHECK_EQ(t[3].type, TrackType::Sub);
	CHECK_EQ(trackLabel(t[3], 1), std::string("English · ASS · Signs & Songs · Forced"));

	CHECK_EQ(parseTrackList(nullptr).size(), (size_t)0);
}

static void testChapters()
{
	NodeMap c1, c2, c3;
	c1.dbl("time", 0); c1.str("title", "Opening");
	c2.dbl("time", 15.5); c2.str("title", "00:00:15.500");
	c3.i64("time", 30);	// whole seconds, no title
	std::vector<mpv_node> items = {*c1.done(), *c2.done(), *c3.done()};
	mpv_node_list l{};
	l.num = (int)items.size();
	l.values = items.data();
	mpv_node arr{};
	arr.format = MPV_FORMAT_NODE_ARRAY;
	arr.u.list = &l;

	auto ch = parseChapterList(&arr);
	CHECK_EQ(ch.size(), (size_t)3);
	CHECK_EQ(ch[0].title, std::string("Opening"));
	CHECK_EQ(ch[1].time, 15.5);
	CHECK_EQ(ch[2].time, 30.0);
	CHECK_EQ(ch[2].title, std::string(""));
	CHECK_EQ(parseChapterList(nullptr).size(), (size_t)0);

	CHECK_EQ(chapterUntitled(""), true);
	CHECK_EQ(chapterUntitled("  \t"), true);
	CHECK_EQ(chapterUntitled("00:12:30.000"), true);
	CHECK_EQ(chapterUntitled("12:30"), true);
	CHECK_EQ(chapterUntitled("(unnamed)"), true);
	CHECK_EQ(chapterUntitled("Chapter 03"), false);
	CHECK_EQ(chapterUntitled("1984"), false);
	CHECK_EQ(chapterUntitled("Intro 0:30"), false);
	CHECK_EQ(chapterLabel(ch[0], 1), std::string("Opening"));
	CHECK_EQ(chapterLabel(ch[1], 2), std::string("Chapter 2"));
	CHECK_EQ(chapterLabel(ch[2], 3), std::string("Chapter 3"));

	// the target table: next
	CHECK_EQ(chapterTarget({}, -1, 3, 1), CHAPTER_NONE);
	CHECK_EQ(chapterTarget({}, -1, 3, -1), CHAPTER_NONE);
	CHECK_EQ(chapterTarget(ch, -1, 0, 1), 0);
	CHECK_EQ(chapterTarget(ch, 0, 3, 1), 1);
	CHECK_EQ(chapterTarget(ch, 1, 20, 1), 2);
	CHECK_EQ(chapterTarget(ch, 2, 40, 1), CHAPTER_NONE);
	// previous: past 5 s into a chapter its start, else the one before
	CHECK_EQ(chapterTarget(ch, 1, 21, -1), 1);
	CHECK_EQ(chapterTarget(ch, 1, 20.6, -1), 1);
	CHECK_EQ(chapterTarget(ch, 1, 20.5, -1), 0);	// exactly 5 s in: still the one before
	CHECK_EQ(chapterTarget(ch, 1, 15.5, -1), 0);
	CHECK_EQ(chapterTarget(ch, 2, 36, -1), 2);
	// the first chapter: its start (0) is the file's, so nothing before it; a later start goes to 0
	CHECK_EQ(chapterTarget(ch, 0, 2, -1), CHAPTER_NONE);
	CHECK_EQ(chapterTarget(ch, 0, 9, -1), 0);
	std::vector<Chapter> late = {{10, "A"}, {20, "B"}};
	CHECK_EQ(chapterTarget(late, -1, 4, -1), CHAPTER_FILE_START);
	CHECK_EQ(chapterTarget(late, 0, 12, -1), CHAPTER_FILE_START);
	CHECK_EQ(chapterTarget(late, 0, 16, -1), 0);
	CHECK_EQ(chapterTarget(late, -1, 4, 1), 0);
	std::vector<Chapter> nearZero = {{0.3, "A"}, {20, "B"}};
	CHECK_EQ(chapterTarget(nearZero, 0, 1, -1), CHAPTER_NONE);
}

static void testSpeed()
{
	CHECK_EQ(speedChoices().size(), (size_t)5);
	CHECK_EQ(speedChoices().front(), 0.5);
	CHECK_EQ(speedChoices().back(), 2.5);
	CHECK_EQ(stepSpeed(1.0, 1), 1.5);
	CHECK_EQ(stepSpeed(2.5, 1), 2.5);		// stops at the top
	CHECK_EQ(stepSpeed(2.5, 1, true), 0.5);	// a tap goes round
	CHECK_EQ(stepSpeed(0.5, -1), 0.5);
	CHECK_EQ(stepSpeed(1.25, -1), 1.0);	// from a speed set elsewhere: the next one down
	CHECK_EQ(speedLabel(1.5), std::string("1.5x"));
	CHECK_EQ(speedLabel(1.0), std::string("1x"));
	CHECK_EQ(formatBytes(512), std::string("512 B"));
	CHECK_EQ(formatBytes(1536), std::string("1.5 KB"));
	CHECK_EQ(formatBytes(734003200), std::string("700 MB"));
	CHECK_EQ(formatBitrate(128000), std::string("128 kb/s"));
	CHECK_EQ(formatBitrate(4500000), std::string("4.5 Mb/s"));
	CHECK_EQ(timeLeft(400, 1000, 1), 600.0);
	CHECK_EQ(timeLeft(400, 1000, 2), 300.0);	// at 2x it's over in half the time
	CHECK_EQ(timeLeft(1200, 1000, 1), 0.0);
	CHECK_EQ(timeLeft(-1, 1000, 1), -1.0);	// not known yet
	CHECK_EQ(timeLeft(10, -1, 1), -1.0);
}

static void testSubStyle()
{
	SubStyle def;
	CHECK_EQ(styleValueLabel(def, FONT), std::string("Inter"));
	CHECK_EQ(styleValueLabel(def, SIZE), std::string("Medium"));
	CHECK_EQ(styleValueLabel(def, BORDER), std::string("Normal"));

	SubStyle s;
	stepStyle(s, COLOR, 1);
	stepStyle(s, FONT, -1);	// wraps to the last
	CHECK_EQ(styleValueLabel(s, COLOR), std::string("Yellow"));
	CHECK_EQ(styleValueLabel(s, FONT), std::string("Fusion Pixel"));

	std::map<std::string, std::string> props;
	for (auto& p : subStyleProperties(s)) props[p.first] = p.second;
	CHECK_EQ(props["sub-color"], std::string("#FFE45C"));
	CHECK_EQ(props["sub-font"], std::string("Fusion Pixel 12px Prop zh-Hans"));
	CHECK_EQ(props["sub-border-size"], std::string("3"));
	CHECK_EQ(props.size(), (size_t)7);	// (sub-codepage the seventh)

	stepStyle(s, FONT, -2);	// Inter Bold: the same family, bold
	for (auto& p : subStyleProperties(s)) props[p.first] = p.second;
	CHECK_EQ(props["sub-font"], std::string("Inter"));
	CHECK_EQ(props["sub-bold"], std::string("yes"));
	CHECK_EQ(subStyleLook(s).fontFile, std::string("Inter-Bold.ttf"));
	CHECK_EQ(subStyleLook(s).color, 0xFFE45Cu);

	CHECK_EQ(parseSubStyle(serializeSubStyle(s)) == s, true);
	// unknown keys and values are left out; what's missing keeps its default
	SubStyle odd = parseSubStyle("size = huge\ncolor=cyan\nnonsense\n# comment = x\n");
	CHECK_EQ(styleValueLabel(odd, SIZE), std::string("Medium"));
	CHECK_EQ(styleValueLabel(odd, COLOR), std::string("Cyan"));

	// Text encoding: Auto by default (mpv's "auto"); a code page by its iconv name, kept in subtitles.conf
	CHECK_EQ(styleValueLabel(def, ENCODING), std::string("Auto"));
	CHECK_EQ(subEncodingCharset(def), std::string(""));
	props.clear();
	for (auto& p : subStyleProperties(def)) props[p.first] = p.second;
	CHECK_EQ(props["sub-codepage"], std::string("auto"));
	SubStyle enc = parseSubStyle("encoding = cp1250\n");
	CHECK_EQ(subEncodingCharset(enc), std::string("CP1250"));
	CHECK_EQ(styleValueLabel(enc, ENCODING), std::string("C. Europe 1250"));
	for (auto& p : subStyleProperties(enc)) props[p.first] = p.second;
	CHECK_EQ(props["sub-codepage"], std::string("CP1250"));
	CHECK_EQ(subEncodingCharset(parseSubStyle(serializeSubStyle(parseSubStyle("encoding = cp852")))), std::string("CP852"));
}

// issue #9: a Slovene subtitle file in an old code page reads right in the browser
static void testSubtitleCodePages()
{
	const std::string want = "Še čaj, žaba? Ćevapčiči in đuveč, šola.";
	const std::string cp1250 = "\212e \350aj, \236aba? \306evap\350i\350i in \360uve\350, \232ola.", latin2 = "\251e \350aj, \276aba? \306evap\350i\350i in \360uve\350, \271ola.";
	// a file tagged Slovene (movie.sl.srt): Central European first, whatever the guess
	CHECK_EQ(subtitleTextToUtf8(cp1250, "sl"), want);
	CHECK_EQ(subtitleTextToUtf8(cp1250, "slv"), want);
	// the chosen code page first (Settings › Subtitles › Text encoding), even untagged; UTF-8 stays UTF-8
	setSubtitleCharset("ISO-8859-2");
	CHECK_EQ(subtitleTextToUtf8(latin2), want);
	CHECK_EQ(subtitleTextToUtf8(want), want);
	setSubtitleCharset("");
	// untagged, with the guess built in: a longer Russian file in Windows-1251 read as Cyrillic
	const std::string ru = "\317\360\350\342\345\362, \352\340\352 \344\345\353\340? \335\362\356 \357\360\356\342\345\360\352\340 \360\363\361\361\352\350\365 \361\363\341\362\350\362\360\356\342, \342\361\345 \341\363\352\342\373 \344\356\353\346\355\373 \367\350\362\340\362\374\361\377 \357\360\340\342\350\353\374\355\356.";
	if (!guessCharset(ru).empty()) CHECK_EQ(subtitleTextToUtf8(ru), std::string("Привет, как дела? Это проверка русских субтитров, все буквы должны читаться правильно."));
	CHECK_EQ(subtitleFileToVtt("srt", "1\n00:00:01,000 --> 00:00:02,000\n" + cp1250 + "\n", "sl"),
		"WEBVTT\n\n00:00:01.000 --> 00:00:02.000\n" + want + "\n\n");
}

// the themes (theme.h): Yellow is today's values, the table's rules give the spec's worked-out colours
// (docs/redesign/components.md, Themes: from themes.py), the setting reads and writes each by its id, Match theme
// picks the reader's page by the theme, and a swap changes what the names read
// the styles in the theme (docs/notes/2026-11-19-viz-theme.md): Yellow's Night city graph is today's, text for text;
// another theme's take its colours; Faders' and Lanterns' shared inks (docs/notes/2026-11-19-faders-lanterns.md) are
// the theme's: INK 3:1 at least on BG, LINE RULE towards DIM
static uint64_t fnv64(const std::string& s)
{
	uint64_t h = 0xcbf29ce484222325ull;
	for (unsigned char c : s) { h ^= c; h *= 0x100000001b3ull; }
	return h;
}

static void testVizTheme()
{
	char tmpl[] = "/tmp/bp-vizthemeXXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	const std::string dir = made;
	const int was = theme::currentTheme();
	auto graph = [&](int v, bool art) {
		std::string g = visualizerGraphMarked(v, art, dir);
		for (size_t at = g.find(dir); at != std::string::npos; at = g.find(dir, at)) g.replace(at, dir.size(), "/tmp/x");
		return g;
	};
	theme::setTheme(0);
	CHECK_EQ(fnv64(graph(VIS_CITY, false)), 0xa242fd54394c13a4ull);
	CHECK_EQ(fnv64(graph(VIS_CITY, true)), 0x801aa2d70b020947ull);
	const std::string yCity = graph(VIS_CITY, false);
	for (int i = 0; i < theme::themeCount(); i++)
	{
		theme::setTheme(i);
		CHECK_EQ(colourContrast(visualizerInk(), theme::BG) >= 3.0, true);
		CHECK(visualizerLine() != theme::BG);
		if (std::string(theme::themeId(i)) == "sakura")
		{
			std::string c = graph(VIS_CITY, false);
			CHECK_EQ(c != yCity && c.find("city4-sakura-yt.pgm") != std::string::npos, true);
		}
	}
	theme::setTheme(was);
	std::string rm = "rm -rf '" + dir + "'";
	CHECK_EQ(system(rm.c_str()), 0);
}

// Every filter that takes a still (one frame from color=...:r=1:d=1 or movie=) must keep that frame and not end with
// it: a visualizer branch that stops pulling audio blocks [ao] behind the same asplit (the stall). Walks the graph: a
// one-frame source's label is a still; a multi-input filter reading it must say repeat/eof. remap has no framesync
// options and holds its maps (driven by its source); mergeplanes has none either and is never fed a still here.
static void checkStillRepeats(const std::string& g)
{
	std::set<std::string> stills;
	std::vector<std::string> segs;
	for (size_t at = 0; at < g.size();)
	{
		size_t end = g.find(';', at);
		if (end == std::string::npos) end = g.size();
		segs.push_back(g.substr(at, end - at));
		const std::string& s = segs.back();
		if (s.find("r=1:d=1") != std::string::npos || s.find("movie=") != std::string::npos)
		{
			size_t open = s.rfind('[');
			size_t close = open == std::string::npos ? std::string::npos : s.find(']', open);
			if (close != std::string::npos) stills.insert(s.substr(open + 1, close - open - 1));
		}
		at = end + 1;
	}
	for (const std::string& s : segs)
	{
		static const char* FILTERS[] = {"lut2", "overlay", "blend", "mergeplanes", "vstack", "hstack", "remap"};
		size_t f = std::string::npos;
		const char* name = "";
		for (const char* n : FILTERS)
		{
			size_t k = s.find(n);
			if (k != std::string::npos && (k == 0 || !isalnum((unsigned char)s[k - 1])) && k < f) { f = k; name = n; }
		}
		if (f == std::string::npos) continue;
		bool fromStill = false;
		for (size_t open = s.find('['); open != std::string::npos && open < f; open = s.find('[', open + 1))
		{
			size_t close = s.find(']', open);
			if (close == std::string::npos || close > f) break;
			if (stills.count(s.substr(open + 1, close - open - 1))) fromStill = true;
		}
		if (!fromStill) continue;
		if (std::string(name) == "remap") continue;	// (its maps are held; ffmpeg's remap takes no framesync options)
		if (std::string(name) == "mergeplanes") continue;	// (never fed a still here: it takes no repeat option)
		if (std::string(name) == "vstack" || std::string(name) == "hstack")
			CHECK_EQ(s.find("shortest=0") != std::string::npos, true);
		else
			CHECK_EQ(s.find(":eof_action=repeat:shortest=0:repeatlast=1") != std::string::npos, true);
	}
}

// The native visualizers' pure part (src/viznative.h): the bands, the spectrum's levels, the easing, Mirror bars'
// shapes, the clock
static void testTitleMarquee()
{
	// the timing (docs/redesign/components.md, Title marquee): 100 units over a 60-unit box in 28-px type (2 units a
	// step): rests 1.5 s, moves 40 units in 20 steps (833 ms), rests 1.5 s at its end, fades out and in (300 ms), rests 3 s,
	// again, then done at its start
	using lay::marquee;
	CHECK(marquee(0, 50, 60, 28).done && marquee(5000, 50, 60, 28).offset == 0);	// fits: never moves
	lay::MarqueeAt m = marquee(0, 100, 60, 28);
	CHECK(m.offset == 0 && !m.done && m.fadeRight && !m.fadeLeft && m.alpha == 1);
	CHECK_EQ(marquee(1499, 100, 60, 28).offset, 0);
	CHECK_EQ(marquee(1500, 100, 60, 28).offset, 2);
	CHECK_EQ(marquee(1500 + 500, 100, 60, 28).offset, 2 * (500 * 24 / 1000 + 1));
	m = marquee(1500 + 900, 100, 60, 28);
	CHECK(m.offset == 40 && !m.fadeRight && m.fadeLeft);	// at its end: no right fade
	const int moveMs = 20 * 1000 / 24, pass = 1500 + moveMs + 1500 + 300;
	m = marquee(1500 + moveMs + 1500 + 75, 100, 60, 28);
	CHECK(m.offset == 40 && m.alpha > 0.4f && m.alpha < 0.6f);	// fading out at its end
	m = marquee(1500 + moveMs + 1500 + 225, 100, 60, 28);
	CHECK(m.offset == 0 && m.alpha > 0.4f && m.alpha < 0.6f);	// fading in at its start
	CHECK(!marquee(pass + 1000, 100, 60, 28).done && marquee(pass + 1000, 100, 60, 28).offset == 0);	// the 3 s rest
	CHECK_EQ(marquee(pass + 3000 + 10, 100, 60, 28).offset, 2);	// the second pass moves 3 s after the fade
	CHECK(marquee(2 * pass + 3000 - 1500 + 10, 100, 60, 28).done);	// then done, at its start
	CHECK(marquee(pass + 10, 100, 60, 28, 1).done);	// a row's one pass
	CHECK_EQ(marquee(1500 + 500, 100, 60, 16).offset, 500 * 24 / 1000 + 1);	// under 24: a unit a step
	// steps change while it moves, not while it rests
	CHECK(marquee(100, 100, 60, 28).step == marquee(1400, 100, 60, 28).step);
	CHECK(marquee(1500, 100, 60, 28).step != marquee(1560, 100, 60, 28).step);

	// Repeated start, the spec's table (fits: under 20 letters)
	auto fits = [](const std::string& t) { return t.size() < 20; };
	auto st = [](const std::string& artist, const std::string& album, const std::string& path) {
		return titleStarts(artist, album, path, {});
	};
	CHECK_EQ(shownTitle("Yellow Album - 03 - Sunny Peel (Live at the Old Orchard Hall)", st("", "Yellow Album", "/m/x.flac"), fits),
		std::string("03 - Sunny Peel (Live at the Old Orchard Hall)"));
	CHECK_EQ(shownTitle("Big Buck Bunny - S01E03 - The Butterfly and the Apple Tree", st("", "", "/v/Big Buck Bunny/e3.mkv"), fits),
		std::string("S01E03 - The Butterfly and the Apple Tree"));
	CHECK_EQ(shownTitle("The Plantains - Yellow Album - 03 - Sunny Peel (Live)", st("The Plantains", "Yellow Album", "/m/x.flac"), fits),
		std::string("03 - Sunny Peel (Live)"));
	CHECK_EQ(shownTitle("Yellow Album - 03 - xx", st("", "Yellow Album", "/m/x.flac"), [](const std::string&) { return false; }),
		std::string("Yellow Album - 03 - xx"));	// under three letters left
	CHECK_EQ(shownTitle("Yellow Album Blues, Part Two (Extended Orchard Mix)", st("", "Yellow Album", "/m/x.flac"), fits),
		std::string("Yellow Album Blues, Part Two (Extended Orchard Mix)"));	// no separator
	CHECK_EQ(shownTitle("Sunny Peel", st("", "Sunny Peel", "/m/x.flac"), fits), std::string("Sunny Peel"));	// fits
	CHECK_EQ(shownTitle("yellow album: Ripe by Friday and more", st("", "Yellow Album", "/m/x.flac"), fits),
		std::string("Ripe by Friday and more"));	// case aside, ": "
	// a list's shared start: three names or more, up to a separator, four letters or more
	CHECK_EQ(sharedStart({"Show Name - 01 - Pilot.mkv", "Show Name - 02 - Two.mkv", "Show Name - 03 - Three.mkv"}), std::string("Show Name"));
	CHECK_EQ(sharedStart({"Show Name - 01.mkv", "Show Name - 02.mkv"}), std::string(""));
	CHECK_EQ(sharedStart({"Ab - 1", "Ab - 2", "Ab - 3"}), std::string(""));
	CHECK_EQ(sharedStart({"Track one", "Track two", "Track three"}), std::string(""));
	// the setting: on by default, kept by its key
	CHECK(Settings{}.scrollTitles);
	CHECK(!parseSettings("scroll-titles = no\n").scrollTitles);
}

static void testVizNative()
{
	const std::vector<int> e = vizBandEdges(VN_BARS, VN_FFT, VN_RATE, 40, 14000);
	CHECK_EQ((int)e.size(), VN_BARS + 1);
	bool rising = true;
	for (size_t i = 1; i < e.size(); i++) rising = rising && e[i] > e[i - 1];
	CHECK(rising);
	CHECK_EQ(e[0], 1);	// 40 Hz: bin 1 (31.25 Hz a bin)
	CHECK_EQ(e[1] - e[0], 1);	// the bass bands one bin each
	CHECK(e[VN_BARS] <= VN_FFT / 2 && e[VN_BARS] >= 440);	// up to ~14 kHz
	CHECK(e[VN_BARS] - e[VN_BARS - 1] > 10);	// the top bands wide (log spaced)

	// a sine's tallest bar is the band holding its frequency; silence draws nothing
	VizSpectrum sp;
	CHECK(sp.ok());
	std::vector<float> in(VN_FFT), mag(VN_FFT / 2);
	float t[VN_BARS];
	auto bandOf = [&](double hz) {
		int bin = (int)std::lround(hz / ((double)VN_RATE / VN_FFT));
		for (int i = 0; i < VN_BARS; i++)
			if (bin >= e[i] && bin < e[i + 1]) return i;
		return -1;
	};
	for (double hz : {100.0, 1000.0, 5000.0})
	{
		for (int i = 0; i < VN_FFT; i++) in[i] = (float)(0.5 * std::sin(2 * M_PI * hz * i / VN_RATE));
		sp.magnitudes(in.data(), mag.data());
		vizMirrorTargets(mag.data(), e, VN_RATE, VN_FFT, t);
		int top = (int)(std::max_element(t, t + VN_BARS) - t);
		CHECK_EQ(t[bandOf(hz)], t[top]);	// (its neighbours may reach the top too: the window's spread)
		CHECK(t[top] > 200);
		CHECK_EQ(t[0 == top ? VN_BARS - 1 : 0], 0.0f);	// far from it: nothing
	}
	std::fill(in.begin(), in.end(), 0.0f);
	sp.magnitudes(in.data(), mag.data());
	vizMirrorTargets(mag.data(), e, VN_RATE, VN_FFT, t);
	CHECK_EQ(*std::max_element(t, t + VN_BARS), 0.0f);

	// an LED meter: up at once, down by the whole height over 0.15 s
	CHECK_EQ(vizEase(10, 200, 0.016), 200.0f);
	CHECK(std::fabs(vizEase(252, 0, 0.075) - 126) < 0.5);
	CHECK_EQ(vizEase(252, 0, 0.15), 0.0f);
	CHECK_EQ(vizEase(252, 100, 1.0), 100.0f);

	// Mirror bars: the line, then a bar for each level that shows; the graph's heights
	float lv[VN_BARS] = {};
	lv[0] = VN_TOP;
	lv[39] = 1;
	std::vector<VizRect> r;
	mirrorBarsRects(lv, VN_BARS, false, r);
	CHECK_EQ((int)r.size(), 3);
	CHECK_EQ(r[0].ink, 1);
	CHECK(r[0].y0 == 238 && r[0].y1 == 242 && r[0].x1 == 640);
	CHECK(r[1].ink == 0 && r[1].x0 == 2 && r[1].x1 == 14 && r[1].y0 == 22 && r[1].y1 == 458);
	CHECK(r[2].y0 == 238 && r[2].y1 == 242 && r[2].x1 == 638);
	mirrorBarsRects(lv, VN_BARS, true, r);
	CHECK(r[0].y0 == 378 && r[1].y0 == 286 && r[1].y1 == 474);	// the band: rows 280..480
	// a card over the bars: cut round it (the line split in two, the bar's top and bottom kept)
	vizCutOut(r, {0, 300, 100, 400, 0});
	float area = 0;
	for (auto& q : r) area += (q.x1 - q.x0) * (q.y1 - q.y0);
	CHECK_EQ(area, 540.0f * 4 + 12 * (14 + 74) + 12 * 4);

	// every native style: its band count, sound edges, and its shapes at silence and at full
	const int styles[] = {VIS_MIRROR, VIS_PEAKS_BANANA, VIS_DOTS, VIS_STEPS, VIS_BARCODE, VIS_RINGS, VIS_HORIZON};
	const int bars[] = {40, 64, 32, 20, 96, 10, 20};
	for (int k = 0; k < 7; k++)
	{
		CHECK(vizNativeStyle(styles[k]));
		CHECK_EQ(vizStyleBands(styles[k]).bars, bars[k]);
		const std::vector<int> se = vizBandEdges(bars[k], VN_FFT, VN_RATE, 40, 14000);
		bool up = se.front() >= 1 && se.back() <= VN_FFT / 2;
		for (size_t i = 1; i < se.size(); i++) up = up && se[i] > se[i - 1];
		CHECK(up);
	}
	CHECK(!vizNativeStyle(VIS_CITY));
	CHECK(vizStyleBands(VIS_PEAKS_BANANA).plain && !vizStyleBands(VIS_DOTS).plain);
	auto inksOf = [](const std::vector<VizRect>& rs, int ink) { int c = 0; for (auto& q : rs) c += q.ink == ink; return c; };
	VizStyleState st;
	// Peaks: silent, 64 caps on the foot and the four faint lines; caps fall 102 levels a second
	st.reset(VIS_PEAKS_BANANA);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_TEXT), 64);
	CHECK_EQ(inksOf(r, VI_WHITE), 4);
	CHECK_EQ(inksOf(r, VI_ACCENT), 0);
	st.targets[0] = 250;
	vizStep(st, 0.016);
	CHECK_EQ(st.levels[0], 250.0f);
	st.targets[0] = 0;
	vizStep(st, 1.0);
	CHECK(st.levels[0] == 0 && std::fabs(st.holds[0] - 148) < 0.01);
	vizShapes(st, true, r);
	CHECK_EQ(inksOf(r, VI_WHITE), 0);	// (no lines in the band)
	// Dots: 32 x 17 dots (3 boxes each) from 120 down alone (75% of the height), all lit at full
	st.reset(VIS_DOTS);
	vizShapes(st, false, r);
	CHECK_EQ((int)r.size(), 32 * 17 * 3);
	CHECK_EQ(inksOf(r, VI_BUTTON), 32 * 17 * 3);
	float topY = 480;
	for (auto& q : r) topY = std::min(topY, q.y0);
	CHECK_EQ(topY, 122.0f);
	for (int i = 0; i < 32; i++) st.targets[i] = VN_TOP;
	vizStep(st, 0.016);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_ACCENT), 32 * 17 * 3);
	vizShapes(st, true, r);
	CHECK_EQ((int)r.size(), 32 * 9 * 3);
	// Steps: at full, the fill reaches 120 alone (75%), 280 in the band; the peak line held 73.9 a second
	st.reset(VIS_STEPS);
	for (int i = 0; i < 20; i++) st.targets[i] = VN_TOP;
	vizStep(st, 0.016);
	vizShapes(st, false, r);
	topY = 480;
	for (auto& q : r) topY = std::min(topY, q.y0);
	CHECK_EQ(topY, 120.0f);
	vizShapes(st, true, r);
	topY = 480;
	for (auto& q : r) topY = std::min(topY, q.y0);
	CHECK_EQ(topY, 280.0f);
	for (int i = 0; i < 20; i++) st.targets[i] = 0;
	vizStep(st, 1.0);
	CHECK(std::fabs(st.holds[0] - (252 - 73.9f)) < 0.01);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_DIM), 20);	// the peaks, still up
	// Barcode: 96 hairlines, faint at silence, the accent at full
	st.reset(VIS_BARCODE);
	vizShapes(st, false, r);
	CHECK_EQ((int)r.size(), 96);
	CHECK(r[0].mix == 0 && r[0].x0 == 0 && r[95].x0 == 2 * 317 && r[0].y1 - r[0].y0 == 480);
	// Rings: ten faint guides and the dot at silence; the first ring at its widest at full
	st.reset(VIS_RINGS);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_BUTTON), 10);
	CHECK_EQ(inksOf(r, VI_TEXT), 1);
	st.targets[0] = VN_TOP;
	vizStep(st, 0.016);
	vizShapes(st, false, r);
	CHECK(r[0].ink == VI_ACCENT && std::fabs((r[0].y1 - r[0].x1) - 4 * 0.42f * 10.6f) < 0.01);
	// Horizon: the skyline two thirds of the sky at full (107 of 160 rows), mirrored, with its striped reflection
	st.reset(VIS_HORIZON);
	for (int i = 0; i < 20; i++) st.targets[i] = VN_TOP;
	vizStep(st, 0.016);
	vizShapes(st, false, r);
	int sky = 0, stripes = 0;
	for (auto& q : r)
	{
		if (q.ink == VI_ACCENT) { sky++; CHECK_EQ(q.y1 - q.y0, 214.0f); }
		if (q.ink == VI_DIM && q.y1 - q.y0 == 2) stripes++;
	}
	CHECK_EQ(sky, 40);
	CHECK(stripes > 10);

	// the final ten (2026-11-19): all drawn by the player; the new six's band counts
	for (int v : VIS_SHOWN) CHECK(vizNativeStyle(v));
	CHECK_EQ(vizStyleBands(VIS_RIBBON).bars, 48);
	CHECK_EQ(vizStyleBands(VIS_FADERS).bars, 16);
	CHECK(vizStyleBands(VIS_FADERS).cut && vizStyleBands(VIS_RIBBON).cut);
	CHECK(vizFullPanel(VIS_SPARKS) && vizFullPanel(VIS_STARFIELD) && !vizFullPanel(VIS_RIBBON) && !vizFullPanel(VIS_GRID));
	auto inside = [](const std::vector<VizRect>& rs, float y0) {
		bool ok = true;
		for (auto& q : rs)
			if (q.kind == 2) ok = ok && std::isfinite(q.x0) && std::isfinite(q.y3) && q.alpha >= 0 && q.alpha <= 1 && q.alpha2 >= 0 && q.alpha2 <= 1;
			else if (q.kind == 0) ok = ok && q.y0 >= y0 - 1 && q.y1 <= 481;
		return ok;
	};
	// the loudness: silence 0, a full-scale sine 1; the beat: a jump of the bass over its mean, at most four a second
	{
		std::vector<float> sil(VN_FFT, 0.0f), sine(VN_FFT);
		for (int i = 0; i < VN_FFT; i++) sine[i] = (float)std::sin(2 * M_PI * 100 * i / VN_RATE);
		CHECK_EQ(vizLoudness(sil.data(), VN_FFT), 0.0f);
		CHECK_EQ(vizLoudness(sine.data(), VN_FFT), 1.0f);
		VizSpectrum sp;
		std::vector<float> m(VN_FFT / 2);
		sp.magnitudes(sine.data(), m.data());
		CHECK(vizBassEnergy(m.data(), VN_RATE, VN_FFT) > 0.1f);
		VizBeat b;
		int beats = 0;
		for (int i = 0; i < 60; i++) beats += b.step(0.001f, 1 / 30.0);	// a steady bed: none
		CHECK_EQ(beats, 0);
		CHECK(b.step(0.2f, 1 / 30.0));	// a kick
		CHECK(!b.step(0.4f, 1 / 30.0));	// (not again a frame later)
		VizBeat q;
		q.step(0, 1);
		CHECK(!q.step(0.00005f, 1));	// (never in silence)
	}
	// Ribbon: the line, its glow and fade within the panel; a flat line at silence sits on the base (422 alone)
	st.reset(VIS_RIBBON);
	vizShapes(st, false, r);
	CHECK(inside(r, 0) && r.size() > 200);
	for (int i = 0; i < 48; i++) st.targets[i] = VN_TOP;
	for (int f = 0; f < 30; f++) vizStep(st, 1 / 30.0);
	CHECK(st.levels[0] > 250 && st.slow[0] > 0 && st.slow[0] < st.levels[0]);
	vizShapes(st, true, r);
	CHECK(inside(r, 280));
	// Grid: a row every 0.1 s, never more than its 12
	st.reset(VIS_GRID);
	vizStep(st, 0.35);
	CHECK_EQ(st.gridCount, 1);	// (a long gap: one row, not a burst)
	for (int f = 0; f < 120; f++) vizStep(st, 1 / 30.0);
	CHECK_EQ(st.gridCount, VizStyleState::GRID_ROWS);
	vizShapes(st, false, r);
	CHECK(inside(r, 0));
	// (2026-11-19, the handheld slowed as the rows filled) a quiet grid hides nothing (no row's fill), and a loud one's
	// fills stop at the foot of the row behind each: none reaches the front row's own foot
	{
		VizStyleState q;
		q.reset(VIS_GRID);
		for (int f = 0; f < 60; f++) vizStep(q, 1 / 30.0);
		vizShapes(q, false, r);
		CHECK_EQ(inksOf(r, VI_BG), 0);
		for (int i = 0; i < VizStyleState::GRID_BANDS; i++) q.targets[i] = VN_TOP;
		for (int f = 0; f < 60; f++) vizStep(q, 1 / 30.0);
		vizShapes(q, false, r);
		float lowest = 0;
		for (auto& b : r) if (b.ink == VI_BG) lowest = std::max(lowest, std::max(b.y2, b.y3));
		CHECK(inksOf(r, VI_BG) > 0 && lowest <= 480 * 0.95f + 0.01f);	// (the front row's foot, yb: it filled to yb + 1)
		CHECK(r.size() < 1100);
	}
	// Sparks: the pool never past its 400 at full with a beat each frame, every live one alive; quiet, they die out
	st.reset(VIS_SPARKS);
	for (int i = 0; i < 32; i++) st.targets[i] = VN_TOP;
	int most = 0;
	for (int f = 0; f < 600; f++)
	{
		st.beats++;
		vizStep(st, f % 7 ? 1 / 60.0 : 0.2);
		most = std::max(most, st.sparkN);
		CHECK(st.sparkN >= 0 && st.sparkN <= VizStyleState::SPARKS);
	}
	CHECK_EQ(most, VizStyleState::SPARKS);
	bool alive = true;
	for (int i = 0; i < st.sparkN; i++) alive = alive && st.sparks[i].life > 0;
	CHECK(alive);
	vizShapes(st, true, r);	// (the whole panel in the band too)
	CHECK_EQ(inksOf(r, VI_TEXT) + inksOf(r, VI_ACCENT), st.sparkN);
	for (int i = 0; i < 32; i++) st.targets[i] = 0;
	for (int f = 0; f < 200; f++) vizStep(st, 1 / 30.0);
	CHECK_EQ(st.sparkN, 0);
	// Starfield: every star in its depth; louder, faster
	st.reset(VIS_STARFIELD);
	st.loud = 0;
	for (int f = 0; f < 30; f++) vizStep(st, 1 / 30.0);
	const float quiet = st.starV;
	st.loud = 1;
	for (int f = 0; f < 300; f++) vizStep(st, 1 / 30.0);
	CHECK(st.starV > quiet * 5);
	bool depth = true;
	for (auto& p : st.stars) depth = depth && p.z >= 0.05f - 0.04f && p.z <= 1;
	CHECK(depth);
	vizShapes(st, false, r);
	CHECK(inside(r, 0) && r.size() >= 100);
	// Strings: eight alone (40 blur quads each), five in the band
	st.reset(VIS_STRINGS);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_BUTTON), 8 * 40);
	vizShapes(st, true, r);
	CHECK_EQ(inksOf(r, VI_BUTTON), 5 * 40);
	CHECK(inside(r, 280));
	// Helix: 32 rungs and 64 beads, a bead bigger as its band is louder
	st.reset(VIS_HELIX);
	vizShapes(st, false, r);
	CHECK(inksOf(r, VI_BUTTON) >= 28);	// (a rung where the strands cross has no height)
	CHECK_EQ(inksOf(r, VI_ACCENT) + inksOf(r, VI_DIM), 64);
	float small = 0;
	for (auto& q : r) if (q.kind == 1) small = std::max(small, q.y1);
	for (int i = 0; i < 32; i++) st.targets[i] = VN_TOP;
	vizStep(st, 1.0);
	vizShapes(st, false, r);
	float big = 0;
	for (auto& q : r) if (q.kind == 1) big = std::max(big, q.y1);
	CHECK(big > small * 2);
	// Faders: sixteen rails (LINE) with a knob (INK) each; silence leaves every knob on the floor, so the lit parts
	// (DIM) have no height; a full band lifts its knob, and let go its peak tick rides above it for 0.35 s
	st.reset(VIS_FADERS);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_LINE), 16);
	CHECK(inksOf(r, VI_INK) >= 16);
	CHECK_EQ(inksOf(r, VI_DIM), 0);
	for (int i = 0; i < 16; i++) st.targets[i] = VN_TOP;
	vizStep(st, 0.016);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_LINE), 16);
	CHECK(inksOf(r, VI_INK) >= 16);
	CHECK_EQ(inksOf(r, VI_DIM), 16);	// (the lit part of each rail, full height)
	float knobTop = 480;
	for (auto& q : r) if (q.ink == VI_INK) knobTop = std::min(knobTop, q.kind == 2 ? std::min(std::min(q.y0, q.y1), std::min(q.y2, q.y3)) : q.y0);
	CHECK(std::fabs(knobTop - (150 + 6 - 6)) < 0.01f);
	for (int i = 0; i < 16; i++) st.targets[i] = 0;
	vizStep(st, 0.2);
	CHECK(st.levels[0] == 0 && st.holds[0] > VN_TOP * 0.9f);
	vizShapes(st, false, r);
	CHECK_EQ(inksOf(r, VI_DIM), 16);	// (the ticks)
	vizShapes(st, true, r);	// the band: rails 310 to 456, nothing above row 280
	bool inBand = true;
	for (auto& q : r) if (q.y0 < 280 || q.y1 > 481) inBand = false;
	CHECK(inBand);

	// Lanterns: a string of seven (nine in the band); at rest unlit paper (INK_RAMP at 0, so BUTTON), no halo; the
	// beat swings them and loud paper lights (a halo of INK 10% on BG)
	st.reset(VIS_LANTERNS);
	vizShapes(st, false, r);
	CHECK(inksOf(r, VI_INK_RAMP) > 0);
	CHECK_EQ(inksOf(r, VI_INK_BG), 0);
	CHECK(inksOf(r, VI_LINE) > 0);
	for (int i = 0; i < 9; i++) st.targets[i] = VN_TOP;
	st.beats++;
	vizStep(st, 0.1);
	CHECK(st.lnV[0] != 0);
	vizShapes(st, false, r);
	CHECK(inksOf(r, VI_INK_BG) > 0);
	float lit = 0;
	for (auto& q : r) if (q.ink == VI_INK_RAMP) lit = std::max(lit, q.mix);
	CHECK(lit > 0.5f);
	for (int i = 0; i < 9; i++) st.targets[i] = 0;
	for (int f = 0; f < 300; f++) vizStep(st, 1 / 30.0);
	CHECK(st.lnLv[0] < 0.1f && std::fabs(st.lnA[0]) < 0.001f && std::fabs(st.lnV[0]) < 0.004f);
	vizShapes(st, true, r);	// the band: nine smaller ones, all below row 280
	inBand = true;
	for (auto& q : r) if (q.y0 < 280 || q.y1 > 481) inBand = false;
	CHECK(inBand);

	// the five fun ones (2026-11-19): all native, Sleepy moon over the whole panel
	for (int v : {VIS_BOUNCY, VIS_ROCKET, VIS_LANTERNS, VIS_MOON, VIS_DANCE}) CHECK(vizNativeStyle(v));
	CHECK(vizFullPanel(VIS_MOON) && !vizFullPanel(VIS_LANTERNS) && !vizFullPanel(VIS_BOUNCY) && !vizFullPanel(VIS_ROCKET) && !vizFullPanel(VIS_DANCE));
	// Bouncy keys: a beat lands the ball (its key lit) and sends it to another key within seven; the ball's hop is timed
	// by the beat's interval
	st.reset(VIS_BOUNCY);
	for (int i = 0; i < 14; i++) st.targets[i] = i == 12 ? VN_TOP : 40;
	vizStep(st, 0.5);
	const int was = st.to;
	st.beats++;
	vizStep(st, 1 / 30.0);
	CHECK(st.from == was && st.to != was && std::abs(st.to - was) <= 7);	// a landed ball takes the hop at once
	// a beat before it lands does not send it on: it finishes the hop, lands (its key lit), then hops on the beat
	const int target = st.to;
	st.beats++;
	vizStep(st, 1 / 30.0);
	CHECK(st.to == target && st.from == was);
	int frames = 0;
	for (; frames < 40 && st.from != target; frames++) vizStep(st, 1 / 30.0);
	// (the beat that waited sends it on the moment it lands, from the key it landed on, lit)
	CHECK(st.from == target && frames >= 10 && st.hit[target] > 0.5f);
	float bx0, by0, br;
	vizBouncyBall(st, bx0, by0, br);
	for (int f = 0; f < 60; f++) vizStep(st, 1 / 30.0);	// (no beat: it waits on its key)
	float bx1, by1;
	vizBouncyBall(st, bx1, by1, br);
	CHECK(std::fabs(bx1 - (st.to + 0.5f) * 640 / 14) < 0.01f && st.trailN == 9);
	vizShapes(st, false, r);
	CHECK(inside(r, 0) && inksOf(r, VI_ACCENT) > 0);
	// Rocket: its 40 stars stay on the panel's width
	st.reset(VIS_ROCKET);
	st.loud = 1;
	for (int f = 0; f < 200; f++) vizStep(st, 1 / 30.0);
	bool onPanel = true;
	for (auto& q : st.streaks) onPanel = onPanel && q.x >= -30 - 40 && q.x <= 670;
	CHECK(onPanel);
	vizShapes(st, true, r);
	CHECK(r.size() > 40);
	CHECK(vizBehindArt(VIS_ROCKET) && vizBehindArt(VIS_BOUNCY) && !vizFullPanel(VIS_ROCKET) && !vizBehindArt(VIS_DANCE));
	float starTop = 480;
	for (auto& q : r) if (q.kind == 2 && q.ink == VI_DIM_BG) starTop = std::min(starTop, std::min(q.y0, q.y3));
	CHECK(starTop < 200);	// (in the band, its stars streak over the whole panel)
	// Sleepy moon: awake past its line on the loudness over a second, asleep again only under the lower one
	st.reset(VIS_MOON);
	st.avg = 0.3f;
	vizStep(st, 1 / 30.0);
	CHECK(!st.awake);
	st.avg = 0.65f;
	vizStep(st, 1 / 30.0);
	CHECK(st.awake);
	st.avg = 0.55f;
	vizStep(st, 1 / 30.0);
	CHECK(st.awake);
	st.avg = 0.45f;
	vizStep(st, 1 / 30.0);
	CHECK(!st.awake);
	vizShapes(st, false, r);
	CHECK(inside(r, 0) && r.size() > 50);
	// (2026-11-19, slow on the handheld) its clouds opaque, no disc (two filled banks), the stars' crosses 3 units thick
	{
		for (int i = 0; i < 20; i++) st.targets[i] = VN_TOP * (i % 3) / 2;
		for (int f = 0; f < 30; f++) vizStep(st, 1 / 30.0);
		vizShapes(st, false, r);
		int clouds = 0, crossBars = 0;
		bool opaque = true;
		for (auto& q : r)
		{
			if ((q.ink == VI_DIM_BG || q.ink == VI_BUTTON) && q.y0 > 200) clouds++, opaque = opaque && q.alpha >= 1 && q.kind == 2;
			if (q.kind == 0 && (q.ink == VI_DIM || q.ink == VI_TEXT) && (std::fabs(q.y1 - q.y0 - 3) < 0.01f || std::fabs(q.x1 - q.x0 - 3) < 0.01f)) crossBars++;
		}
		CHECK(clouds > 96 && opaque);
		CHECK(crossBars > 20 && crossBars % 2 == 0);
	}
	// Dance line: twelve dancers, the line swaying a half turn a beat
	st.reset(VIS_DANCE);
	vizStep(st, 0.55);
	CHECK(std::fabs(st.phase - M_PI) < 0.01);
	vizShapes(st, true, r);
	CHECK(inside(r, 280) && inksOf(r, VI_BUTTON) == 1 + 12);

	// the clock: on at the speed while moving, held otherwise
	VizClock c;
	CHECK_EQ(c.at(5), -1.0);
	c.pts = 10;
	c.atNs = 1000000000ull;
	c.speed = 2;
	CHECK_EQ(c.at(1500000000ull), 10.0);
	c.moving = true;
	CHECK(std::fabs(c.at(1500000000ull) - 11) < 1e-9);
}

// The six simple styles (src/viz_simple.cpp): the graph rules, the theme's colours in them
static void testVizSimple()
{
	char tmpl[] = "/tmp/bp-vizsimpleXXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	const std::string dir = made;
	const int was = theme::currentTheme();
	const int styles[] = {VIS_MIRROR, VIS_DOTS, VIS_HORIZON, VIS_STEPS, VIS_BARCODE, VIS_RINGS};
	theme::setTheme(0);
	std::vector<std::string> yellow;
	for (int v : styles)
		for (bool art : {false, true})
		{
			std::string g = visualizerGraph(v, art, dir, 45);
			yellow.push_back(g);
			checkStillRepeats(g);
			CHECK_EQ(g.find("aformat=sample_rates=44100|48000") != std::string::npos, true);
			CHECK_EQ(g.find("loop=") == std::string::npos && g.find("rgb") == std::string::npos && g.find("colorkey") == std::string::npos, true);
			CHECK_EQ(g.find("rate=45") != std::string::npos && g.find("rate=60") == std::string::npos, true);	// at the setting's rate
			CHECK_EQ(g.find("mergeplanes=0x001020:yuv420p") != std::string::npos, true);
			CHECK_EQ(g.find("[vid1]") != std::string::npos, art);
			CHECK_EQ(g.find("vstack=shortest=0 [vo]") != std::string::npos, art);
			CHECK_EQ(g.find("bplut"), std::string::npos);	// (the markers made plain)
			// the song's band on the theme's ground: the art's input swapped for one frame of it, as every style's
			if (art) CHECK_EQ(vizPlaceArt(g, 0, 0, 0, "0x101010", "0x101010").find("[vid1]"), std::string::npos);
		}
	// none reads stills but Rings: the same graph with a folder or without
	for (int v : styles)
		if (v != VIS_RINGS) CHECK_EQ(visualizerGraph(v, true, dir) == visualizerGraph(v, true), true);
	// Rings: its quarter tables written and read by movie=, laid round by remap and mirrored; without them, as Peaks
	{
		std::string r = visualizerGraph(VIS_RINGS, false, dir);
		CHECK_EQ(r.find("movie='" + dir + "/rings1-ax.pgm'") != std::string::npos && r.find("remap") != std::string::npos, true);
		CHECK_EQ(r.find("hflip") != std::string::npos && r.find("vflip") != std::string::npos, true);
		CHECK_EQ(pgmFileOk(dir + "/rings1-sx.pgm", pgmFileSize(50, 50, 65535)), true);
		CHECK_EQ(visualizerGraph(VIS_RINGS, false) == visualizerGraph(VIS_PEAKS_BANANA, false), true);
		CHECK_EQ(visualizerNeedsMaps(VIS_RINGS) && !visualizerNeedsMaps(VIS_BARCODE), true);
	}
	// Barcode: 96 levels along the row
	CHECK_EQ(visualizerGraph(VIS_BARCODE, false).find("crop=96:256:0:0") != std::string::npos, true);
	// Horizon: the row mirrored (bass in the middle), the reflection flipped; Area's and Radial's ids read as the new ones
	CHECK_EQ(visualizerGraph(VIS_HORIZON, false).find("hflip") != std::string::npos && visualizerGraph(VIS_HORIZON, false).find("vflip") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_HORIZON, false).find("vstack=shortest=0") != std::string::npos, true);	// its reflection's still never ends the stack
	CHECK_EQ(visualizerGraph(VIS_AREA, false) == visualizerGraph(VIS_HORIZON, false), true);
	CHECK_EQ(visualizerGraph(VIS_RADIAL, true) == visualizerGraph(VIS_STEPS, true), true);
	CHECK_EQ(visualizerGraph(VIS_STEPS, false).find("remap"), std::string::npos);
	// the retired styles' stills, left in the folder by an older build, removed
	{
		std::ofstream(dir + "/circle3-x.pgm") << "x";
		std::ofstream(dir + "/radial3-ax.pgm") << "x";
		std::ofstream(dir + "/fire1-a.pgm") << "x";
		CHECK_EQ(writeVisualizerMaps(dir), true);
		CHECK_EQ(access((dir + "/fire1-a.pgm").c_str(), F_OK) != 0, true);
		CHECK_EQ(access((dir + "/circle3-x.pgm").c_str(), F_OK) != 0, true);
		CHECK_EQ(access((dir + "/radial3-ax.pgm").c_str(), F_OK) != 0, true);
	}
	// another theme: other colours in every graph
	for (int i = 1; i < theme::themeCount(); i++)
		if (std::string(theme::themeId(i)) == "sakura")
		{
			theme::setTheme(i);
			size_t k = 0;
			for (int v : styles)
				for (bool art : {false, true}) CHECK_EQ(visualizerGraph(v, art, dir, 45) != yellow[k++], true);
		}
	theme::setTheme(was);
	std::string rm = "rm -rf '" + dir + "'";
	CHECK_EQ(system(rm.c_str()), 0);
}

static void testThemes()
{
	using namespace theme;
	auto hx = [](Rgb c) { char s[8]; snprintf(s, sizeof s, "%02X%02X%02X", c.r, c.g, c.b); return std::string(s); };
	CHECK_EQ(themeCount() >= 7, true);
	CHECK_EQ(std::string(themeId(0)), "yellow");
	CHECK_EQ(currentTheme(), 0);
	// Yellow, value for value as before themes
	CHECK_EQ(hx(BG) + hx(SURFACE) + hx(BUTTON) + hx(PRESSED) + hx(TRACK) + hx(RULE), "00000012111626242E3E3B4A1E1D242A2833");
	CHECK_EQ(hx(TEXT) + hx(DIM) + hx(DIM_ON) + hx(ACCENT) + hx(ON_ACCENT) + hx(DANGER), "E8E2D38F8A80ABA597FFD23F000000F0645A");
	CHECK_EQ(hx(TOP_CARD) + hx(TOP_TITLE) + hx(TOP_SUB) + hx(TOP_TRACK) + hx(TOP_SQUARE), "0B0A0DFFD23F8F8A8026242E121116");
	CHECK_EQ(hx(RAIL), "0B0A0D");
	CHECK_EQ(hx(edgeOf(BUTTON)) + hx(lipOf(BUTTON)) + hx(edgeOf(ACCENT)) + hx(lipOf(ACCENT)), "605D601B1920F8D76BB3932C");
	// the ids are unique, and each reads back as itself
	std::set<std::string> ids;
	for (int i = 0; i < themeCount(); i++)
	{
		CHECK_EQ(ids.insert(themeId(i)).second, true);
		Settings s;
		s.theme = i;
		CHECK_EQ(parseSettings(serializeSettings(s)).theme, i);
		// the TOP_ tokens are dark in every theme (a card over a film); so is the veil-free top card's body
		const Palette& p = palette(i);
		CHECK_EQ(p.TOP_CARD.r + p.TOP_CARD.g + p.TOP_CARD.b < 3 * 64, true);
	}
	CHECK_EQ(parseSettings("theme = no-such\n").theme, Settings().theme);
	CHECK_EQ(std::string(theme::themeIds()[Settings().theme]), std::string("dark"));	// the default
	// eighteen, in the stepper's order (docs/redesign/themes.py ORDER)
	{
		std::string order;
		for (int i = 0; i < themeCount(); i++) order += std::string(themeId(i)) + " ";
		CHECK_EQ(order, std::string("yellow dark midnight-blue dark-purple dark-red pink coffee mint retro-green sunset candy 16-bit "
			"16-bit-lavender 32-bit sakura gundam light high-contrast "));
	}
	// 16-bit Lavender and Sakura: light-bodied, their own RAIL, the Light page, top cards from Dark purple and Pink
	for (int i = 0; i < themeCount(); i++)
	{
		std::string id = themeId(i);
		const Palette& p = palette(i);
		if (id == "16-bit-lavender")
		{
			CHECK_EQ(hx(p.BG) + hx(p.SURFACE) + hx(p.BUTTON) + hx(p.RAIL) + hx(p.ACCENT) + hx(p.TEXT), "C2C2C2D4D4D6B5AFE1B8B8BA4E33753B3B3B");
			CHECK_EQ(p.EDGE_MIX, 80);
			CHECK_EQ(hx(p.TOP_TITLE), "B79CFF");
			CHECK_EQ(p.page, 1);
		}
		if (id == "sakura")
		{
			CHECK_EQ(hx(p.BG) + hx(p.SURFACE) + hx(p.BUTTON) + hx(p.RAIL) + hx(p.ACCENT) + hx(p.TEXT), "FFE6E0FFF3EFE8B3CFFACFD8852A59561F33");
			CHECK_EQ(hx(p.DANGER) + hx(p.ON_ACCENT), "7A3800FFE6E0");
			CHECK_EQ(hx(p.TOP_TITLE), "FF8FC7");
			CHECK_EQ(p.page, 1);
		}
		// Gundam (the owner's mock-up): white tiles on a cool pale ground, navy keys with white lettering and a yellow
		// focus edge, a red primary key, a blue accent (the bar, caps, Playing), a navy hint bar; other themes keep keys
		// and hints as before
		if (id == "gundam")
		{
			CHECK_EQ(hx(p.BG) + hx(p.SURFACE) + hx(p.BUTTON) + hx(p.RAIL) + hx(p.ACCENT) + hx(p.TEXT), "D9DFECFFFFFFECEFF6172E6B2C52B3141B33");
			CHECK_EQ(hx(p.PRESSED) + hx(p.TRACK) + hx(p.RULE) + hx(p.DIM) + hx(p.DIM_ON) + hx(p.ON_RAIL), "CBD3E4C6CEDFB4BDD053546A43445AC9D3EE");
			CHECK_EQ(hx(p.KEY) + hx(p.ON_KEY) + hx(p.KEY_FOCUS) + hx(p.HINT_BAR) + hx(p.PRIMARY) + hx(p.ON_PRIMARY), "2C52B3FFFFFFFFF867172E6BD3222BFFFFFF");
			CHECK_EQ(p.strongKeys, true);
			CHECK_EQ(hx(p.TOP_TITLE), "8CC8FF");
			CHECK_EQ(p.page, 1);
		}
		else
		{
			CHECK_EQ(p.strongKeys, false);
			CHECK_EQ(hx(p.KEY) + hx(p.PRIMARY) + hx(p.HINT_BAR), hx(p.BUTTON) + hx(p.ACCENT) + hx(p.BG));
			CHECK_EQ(hx(p.ON_RAIL), hx(p.DIM_ON));	// the rail's ink, as before when a theme doesn't give it
		}
	}
	// Light: its own RAIL, edges darker than the fill (EDGE_MIX 55), Yellow's top cards; the spec's worked-out values
	int light = -1, contrast = -1, dark = -1;
	for (int i = 0; i < themeCount(); i++)
	{
		std::string id = themeId(i);
		if (id == "light") light = i;
		if (id == "high-contrast") contrast = i;
		if (id == "dark") dark = i;
	}
	CHECK_EQ(light > 0 && contrast > 0 && dark > 0, true);
	const Palette& L = palette(light);
	CHECK_EQ(hx(L.RAIL) + hx(edgeOf(L.BUTTON, L.TEXT, L.EDGE_MIX)) + hx(edgeOf(L.SURFACE, L.TEXT, L.EDGE_MIX)), "ECE7DB767370828081");
	CHECK_EQ(hx(edgeOf(L.ACCENT, L.TEXT, L.EDGE_MIX)) + hx(lipOf(L.ACCENT)) + hx(edgeOf(L.DANGER, L.TEXT, L.EDGE_MIX)), "2B2E362C3139581F1F");
	CHECK_EQ(hx(L.TOP_CARD) + hx(L.TOP_TITLE), "0B0A0DFFD23F");
	const Palette& K = palette(dark);
	CHECK_EQ(hx(K.RAIL) + hx(K.TOP_CARD) + hx(edgeOf(K.BUTTON, K.TEXT, K.EDGE_MIX)) + hx(lipOf(K.ACCENT)), "12121512121567686DA2A099");
	// Match theme (text-theme's first value, the default): Light's page with Light, Black with High contrast, else Dark;
	// a page chosen by hand holds whatever the theme; an old file's "dark" stays Dark
	Settings m;
	CHECK_EQ(m.txtTheme, TXT_PAGE_MATCH);
	CHECK_EQ(txtPage(m), 0);
	m.theme = light;
	CHECK_EQ(txtPage(m), 1);
	m.theme = contrast;
	CHECK_EQ(txtPage(m), 3);
	Settings old = parseSettings("text-theme = dark\ntheme = light\n");
	CHECK_EQ(txtPage(old), 0);
	CHECK_EQ(txtPage(parseSettings("text-theme = sepia\n")), 2);
	CHECK_EQ(serializeSettings(old).find("text-theme = dark") != std::string::npos, true);
	// a swap: the names read the new values; back to Yellow after
	CHECK_EQ(setTheme(light), true);
	CHECK_EQ(hx(BG) + hx(TEXT), "F7F4EC1B1A20");
	CHECK_EQ(setTheme(light), false);
	CHECK_EQ(setTheme(0), true);
	CHECK_EQ(hx(BG), "000000");
	// the dashboard's blocks: every theme but Yellow, by id
	std::string css = themeCss();
	CHECK_EQ(css.find("data-theme=\"yellow\"") == std::string::npos, true);
	CHECK_EQ(css.find(":root[data-theme=\"light\"]{color-scheme:light;--bg:#f7f4ec;") != std::string::npos, true);
	// strong keys: Gundam's navy keys and red primary; a theme without them keeps the button and accent roles
	CHECK_EQ(css.find("--key:#2c52b3;--on-key:#ffffff;--key-focus:#fff867;--hint-bar:#172e6b;--on-hint:#ffffff;--primary:#d3222b;--on-primary:#ffffff;--on-rail:#c9d3ee;") != std::string::npos, true);
	CHECK_EQ(css.find(":root[data-theme=\"light\"]{color-scheme:light;--bg:#f7f4ec;--surface:#fffdf8;") != std::string::npos, true);
	CHECK_EQ(css.find("--key:#e6e0d2;--on-key:#1b1a20;--key-focus:#3f4652;--hint-bar:#f7f4ec;--on-hint:#55514a;--primary:#3f4652;--on-primary:#fffdf8;") != std::string::npos, true);
	// the Clean style's selected tint: ACCENT 17% over the ground (Yellow is current here)
	CHECK_EQ(hx(theme::tintOf(theme::palette(0).BG)), "2B230A");
	CHECK_EQ(hx(theme::tintOf(theme::palette(0).SURFACE)), "3A311C");
}

// the settings table (SettingDef): every entry reads what it writes, an old settings.conf reads as it did before the
// table (values captured from the build before it), and the page's text and stepping come from the entry
static void testSettingsTable()
{
	const auto& defs = settingDefs();
	std::string plain = serializeSettings(Settings());
	CHECK_EQ(serializeSettings(parseSettings(plain)), plain);
	// the look: there is no Style setting; Clean is every theme but High contrast, which is Classic. Its radii are the
	// page's; a key keeps R_BUTTON (10) whatever the style, which is what Kit::key draws with
	{
		CHECK_EQ(settingIndex("style") < 0, true);
		CHECK_EQ(serializeSettings(Settings()).find("\nstyle = ") == std::string::npos, true);
		int contrast = theme::themeCount() - 1;
		CHECK_EQ(std::string(theme::themeId(contrast)), "high-contrast");
		CHECK_EQ(theme::setTheme(contrast), true);
		CHECK_EQ(theme::clean, false);
		CHECK_EQ(theme::drawingClean(), false);
		CHECK_EQ(theme::setTheme(0), true);	// Yellow, the first: Clean
		CHECK_EQ(theme::clean, true);
		CHECK_EQ(theme::drawingClean(), true);
		CHECK_EQ(theme::R_BUTTON, 10);	// a key's own radius
		CHECK_EQ(theme::kitRadius(theme::R_BUTTON), 12);
		CHECK_EQ(theme::kitRadius(theme::R_TILE), 12);
		CHECK_EQ(theme::kitRadius(theme::R_CHIP), 6);	// (a cap's and a bar's 6: not a pressed box)
		CHECK_EQ(theme::kitRadius(theme::R_CAP), 6);
		CHECK_EQ(theme::kitRadius(theme::R_SHEET), theme::R_SHEET);
		theme::classicDepth = 1;	// (Kit::ClassicHere: the photo viewer, the keyboard)
		CHECK_EQ(theme::drawingClean(), false);
		CHECK_EQ(theme::kitRadius(theme::R_BUTTON), 10);
		theme::classicDepth = 0;
		CHECK_EQ(theme::drawingClean(), true);
	}
	std::set<std::string> keys;
	for (size_t i = 0; i < defs.size(); i++)
	{
		const SettingDef& d = defs[i];
		CHECK_EQ(keys.insert(d.key).second, true);	// a key twice would be read by its first entry only
		CHECK_EQ(settingIndex(d.key), (int)i);
		// a row on the page has what a row shows; a choice its value texts and a flag its words
		if (d.group != SG_NONE)
		{
			CHECK_EQ(std::string(d.label).empty(), false);
			CHECK_EQ(std::string(d.help).empty(), false);
		}
		if (d.kind == SettingDef::CHOICE && d.group != SG_NONE) CHECK_EQ(d.shown != nullptr, true);
		// each value it can take is written, read back and written the same; Left and Right reach each of them
		Settings s;
		for (int k = 0; k < 8 && d.kind != SettingDef::TEXT && d.kind != SettingDef::CUSTOM; k++)
		{
			stepSetting(d, s, k < 4 ? 1 : -1);
			std::string once = serializeSettings(s);
			CHECK_EQ(serializeSettings(parseSettings(once)), once);
			if (d.group != SG_NONE) CHECK_EQ(settingValueText(d, s).empty(), false);
		}
	}
	// the page's rows come in their places, by group
	auto playback = settingsOfGroup(SG_PLAYBACK);
	CHECK_EQ(std::string(defs[playback.front()].key), "remember-position");
	CHECK_EQ(std::string(defs[playback.back()].key), "button-hotkeys");
	auto screen = settingsOfGroup(SG_SCREEN);
	CHECK_EQ(std::string(defs[screen.front()].key), "theme");	// (the group's first row)
	CHECK_EQ(std::string(defs[screen[1]].key), "layout");	// (Console UI, under Theme)
	CHECK_EQ(std::string(defs[screen[2]].key), "same-brightness");
	CHECK_EQ(std::string(defs[screen[3]].key), "screen-off");
	// the layout: Console UI by default; a file from before it was asked reads as "not asked" (Ui::SetupBox asks it once)
	CHECK_EQ(Settings().consoleUi, true);
	CHECK_EQ(parseSettings("lid-close=pause\n").layoutAsked, false);
	CHECK_EQ(parseSettings(serializeSettings([] { Settings t; t.consoleUi = false; t.layoutAsked = true; return t; }())).consoleUi, false);
	CHECK_EQ(std::string(defs[screen.back()].key), "clock");
	// the lid's key rows, under When the lid closes: power, volume, shoulders, then incognito
	auto lid = std::find_if(screen.begin(), screen.end(), [&](int i) { return std::string(defs[i].key) == "lid-close"; });
	CHECK_EQ(lid != screen.end(), true);
	CHECK_EQ(std::string(defs[*(lid + 1)].key), "lid-power");
	CHECK_EQ(std::string(defs[*(lid + 2)].key), "lid-volume");
	CHECK_EQ(std::string(defs[*(lid + 3)].key), "lid-shoulder");
	CHECK_EQ(std::string(defs[*(lid + 4)].key), "lid-incognito");
	// the sleep timer's two after the lid's
	CHECK_EQ(std::string(defs[*(lid + 5)].key), "sleep-timer-end");
	CHECK_EQ(std::string(defs[*(lid + 6)].key), "sleep-snooze");
	// the readers' choices moved to Reading from no page at all
	auto reading = settingsOfGroup(SG_READING);
	CHECK_EQ(reading.size(), (size_t)10);	// (with Comics open as, and Screen off in Book)
	CHECK_EQ(std::string(defs[reading.front()].key), "text-font");
	CHECK_EQ(std::string(defs[reading.back()].key), "read-dim-after");	// (Dim the controls while reading, last)
	// the Picture sheet's Adjust and the picture look are kept in the file; a look is a filter, Off none
	{
		Settings a;
		a.videoAdjust[1] = -15;
		a.videoAdjust[3] = 20;
		a.pictureLook = LOOK_SCANLINES;
		Settings b = parseSettings(serializeSettings(a));
		CHECK_EQ(b.videoAdjust[1], -15);
		CHECK_EQ(b.videoAdjust[3], 20);
		CHECK_EQ(b.pictureLook, (int)LOOK_SCANLINES);
		a.lookStrength[LOOK_SVIDEO] = 30;
		CHECK_EQ(parseSettings(serializeSettings(a)).lookStrength[LOOK_SVIDEO], 30);
		CHECK_EQ(serializeSettings(Settings()).find("look-strength"), std::string::npos);	// (all 60: not written)
		CHECK_EQ(serializeSettings(Settings()).find("video-adjust"), std::string::npos);	// (all 0: not written)
	}
	auto files = settingsOfGroup(SG_FILES);
	CHECK_EQ(files.size(), (size_t)4);
	CHECK_EQ(std::string(defs[files[1]].key), "show-hidden-folders");	// (not the file's order: its row's)
	// Left/Right and the value texts as the page had them
	Settings s;
	const SettingDef& vol = defs[settingIndex("volume-max")];
	CHECK_EQ(settingValueText(vol, s), "120%");
	stepSetting(vol, s, 1);
	CHECK_EQ(s.volumeMax, 150);
	stepSetting(vol, s, 1);
	CHECK_EQ(s.volumeMax, 150);	// stops at the end
	stepSetting(vol, s, -1); stepSetting(vol, s, -1); stepSetting(vol, s, -1);
	CHECK_EQ(settingValueText(vol, s), "100%");
	const SettingDef& pre = defs[settingIndex("manga-preload")];
	stepSetting(pre, s, 1);
	CHECK_EQ(settingValueText(pre, s), "6 pages");
	stepSetting(pre, s, 1);
	CHECK_EQ(s.mangaPreload, 2);	// goes round
	const SettingDef& hinge = defs[settingIndex("manga-hinge")];
	s.mangaHinge = 38;
	stepSetting(hinge, s, 1);
	CHECK_EQ(s.mangaHinge, 40);	// onto the step
	CHECK_EQ(settingValueText(hinge, s), "40 px");
	s.mangaHinge = 200;
	stepSetting(hinge, s, 1);
	CHECK_EQ(s.mangaHinge, 200);
	const SettingDef& pan = defs[settingIndex("pan-area")];
	CHECK_EQ(settingValueText(pan, s), "Left");
	stepSetting(pan, s, -1);
	CHECK_EQ(settingValueText(pan, s), "Right");
	CHECK_EQ(serializeSettings(s).find("pan-area = right\n") != std::string::npos, true);
	// the lid's two new rows: Ignored by default, and Close all for incognito
	const SettingDef& sh = defs[settingIndex("lid-shoulder")];
	CHECK_EQ(settingValueText(sh, s), "Ignored");
	stepSetting(sh, s, 1);
	CHECK_EQ(settingValueText(sh, s), "Hold");
	stepSetting(sh, s, 1);
	CHECK_EQ(settingValueText(sh, s), "As usual");
	stepSetting(sh, s, 1);
	CHECK_EQ(settingValueText(sh, s), "Ignored");	// round
	const SettingDef& linc = defs[settingIndex("lid-incognito")];
	CHECK_EQ(settingValueText(linc, s), "Close all");
	stepSetting(linc, s, 1);
	CHECK_EQ(settingValueText(linc, s), "Quit");
	stepSetting(linc, s, 1);
	CHECK_EQ(settingValueText(linc, s), "Nothing");
	const SettingDef& pdfv = defs[settingIndex("pdf-view")];
	CHECK_EQ(settingValueText(pdfv, s), "Single page");
	stepSetting(pdfv, s, 1);
	CHECK_EQ(settingValueText(pdfv, s), "Strip");
	const SettingDef& scr = defs[settingIndex("screen-off")];
	s.screenOffAfter = SOFF_NEVER;
	stepSetting(scr, s, -1);
	CHECK_EQ(s.screenOffAfter, (int)SOFF_NEVER);	// not round
	const SettingDef& clk = defs[settingIndex("clock")];
	stepSetting(clk, s, -1);
	CHECK_EQ(settingValueText(clk, s), "Off");	// round
	const SettingDef& vis = defs[settingIndex("visualizer")];
	s.visualizer = VIS_MIRROR;
	stepSetting(vis, s, 1);
	CHECK_EQ(s.visualizer, (int)VIS_FADERS);	// the styles offered, in order
	// an old file, as it read before the table (hand-made values; each read by the build before it)
	Settings o = parseSettings("visualizer-fps = 045\nmanga-filter = abc\nread-dim = 55\nvolume-max = 130\nmanga-hinge =\nmanga-preload = 03\n"
		"update-remind-after = 99999\nmanga-cache = 2g\nclock = 36h\naudio-display = cover-bars\n");
	CHECK_EQ(o.vizFps, 45);
	CHECK_EQ(o.mangaFilter, 0);	// (atoi: no digits is 0)
	CHECK_EQ(o.readDim, 50);	// (to a ten)
	CHECK_EQ(o.volumeMax, 120);	// (not one of 100, 120, 150)
	CHECK_EQ(o.mangaHinge, 36);	// (blank: left alone)
	CHECK_EQ(o.mangaPreload, 3);	// ("03" is no preload's digits)
	CHECK_EQ(o.updateRemindAfter, 99999LL);
	CHECK_EQ(o.mangaCacheSize, (int)MANGA_CACHE_DEFAULT);	// (not one of its names)
	CHECK_EQ(o.clock, (int)CLOCK_24);
	CHECK_EQ(o.musicShow, (int)SHOW_BOTH);
	Settings o2 = parseSettings("manga-hinge = abc\nmanga-hinge = 201\nmanga-filter =\nread-dim = 85\nmanga-preload = 6\n");
	CHECK_EQ(o2.mangaHinge, 0);	// (atoi again: "abc" is 0, and 201 is past the top)
	CHECK_EQ(o2.readDim, 0);
	CHECK_EQ(o2.mangaPreload, 6);
	// the file's lines and their order, as written before the table
	std::string head = serializeSettings(Settings());
	size_t a = head.find("music-show = "), b = head.find("visualizer = "), c = head.find("update-remind-after");
	CHECK_EQ(a < b, true);
	CHECK_EQ(c, std::string::npos);	// only once there's a time
	CHECK_EQ(head.find("remember-position = yes\n") > head.find("manga-cache = "), true);
}

static void testSettings()
{
	Settings d = parseSettings("");
	CHECK_EQ(d.rememberPosition && d.rememberAudio && d.rememberSubs, true);	// all on by default
	Settings s;
	s.rememberAudio = false;
	stepStyle(s.style, SIZE, 1);
	Settings back = parseSettings(serializeSettings(s));
	CHECK_EQ(back.rememberPosition, true);
	CHECK_EQ(back.rememberAudio, false);
	CHECK_EQ(back.rememberSubs, true);
	CHECK_EQ(back.style == s.style, true);
	CHECK_EQ(parseSettings("remember-subtitles = maybe\n").rememberSubs, true);
	CHECK_EQ(d.rememberFolder, false);	// the browser's folder: off by default
	CHECK_EQ(d.keepHistory, true);		// the play history: on by default
	CHECK_EQ(d.buttonHotkeys, true);	// the buttons over a playing video: on by default
	CHECK_EQ(parseSettings("button-hotkeys = no\n").buttonHotkeys, false);
	CHECK_EQ(d.showHiddenFolders, false);
	CHECK_EQ(parseSettings("show-hidden-folders = yes\n").showHiddenFolders, true);
	CHECK_EQ(d.mangaOn, false);	// the manga reader: off by default
	Settings mg;
	mg.mangaOn = true;
	CHECK_EQ(parseSettings(serializeSettings(mg)).mangaOn, true);
	CHECK_EQ(d.mangaSecureDns, false);	// Secure DNS: the system's lookup until it's turned on
	Settings dns;
	dns.mangaSecureDns = true;
	CHECK_EQ(parseSettings(serializeSettings(dns)).mangaSecureDns, true);
	CHECK_EQ(parseSettings("manga-secure-dns = maybe\n").mangaSecureDns, false);
	CHECK_EQ(d.musicShow, (int)SHOW_BOTH);
	CHECK_EQ(d.visualizer, (int)VIS_RIBBON);
	CHECK_EQ(d.loop, (int)LOOP_OFF);
	Settings m;
	m.musicShow = SHOW_BOTH;
	m.visualizer = VIS_HELIX;
	m.loop = LOOP_ONE;
	Settings mb = parseSettings(serializeSettings(m));
	CHECK_EQ(mb.musicShow == SHOW_BOTH && mb.visualizer == VIS_HELIX && mb.loop == LOOP_ONE, true);
	CHECK_EQ(visualizerGraph(VIS_WAVES, false).rfind("[aid1] asplit [ao] [v]; [v] aformat=sample_rates=44100|48000,showwaves", 0), (size_t)0);
	CHECK_EQ(visualizerGraph(VIS_SPECTRUM, true).find("[vid1]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_SPECTRUM, true).find("showspectrum=s=640x200") != std::string::npos, true);
	// art + visualizer: the art fitted once, only the 640x200 strip drawn each frame over the art's slice (overlay's
	// main, held), showfreqs timed by itself, nothing keyed nor converted per frame
	CHECK_EQ(visualizerGraph(VIS_BARS, true),
		std::string("[aid1] asplit [ao] [a]; [vid1] scale=640:480:force_original_aspect_ratio=decrease,pad=640:480:-1:-1:black,setsar=1,format=rgba,settb=AVTB,split [art1] [art2]; [art1] crop=640:280:0:0 [top]; [art2] crop=640:200:0:280 [under]; [a] aformat=sample_rates=44100|48000:channel_layouts=mono,showfreqs=s=640x200:mode=bar:cmode=combined:ascale=log:fscale=log:win_size=1024:rate=30:colors=0xC08A22|0xC08A22 [s]; [under] [s] overlay=format=rgb:alpha=premultiplied [strip]; [top] [strip] vstack [vo]"));
	// Spectrum over the art: its loudness as alpha, laid on the art in YUV (no frame converted, no colorkey)
	CHECK_EQ(visualizerGraph(VIS_SPECTRUM, true).find("showspectrum=s=640x200:slide=scroll:mode=combined:color=fire:scale=log:fps=30:opacity=4,format=yuva444p [s]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_SPECTRUM, true).find("overlay=format=yuv444 [strip]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_WAVES, true).find("showwaves=s=640x200:mode=cline:split_channels=0:rate=30:colors=0xC08A22|0xC08A22 [s]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_BARS, true).find("loop="), std::string::npos);
	// the visualizer alone: in the filter's own format (a per-frame conversion to yuv420p cost more than the drawing)
	for (int v : {VIS_BARS, VIS_WAVES, VIS_SPECTRUM})
		for (bool art : {false, true})
		{
			std::string g = visualizerGraph(v, art);
			CHECK_EQ(g.find("yuv420p") == std::string::npos && g.find("colorkey") == std::string::npos, true);
			// the sound drawn at 44.1/48 kHz, whatever the file's (a 192 kHz file cost up to twice as much)
			CHECK_EQ(g.find("aformat=sample_rates=44100|48000") != std::string::npos, true);
		}
	CHECK_EQ(visualizerGraph(VIS_BARS, false).find("fps="), std::string::npos);
	// alone, opaque (mpv would show a clear background as a checkerboard)
	CHECK_EQ(visualizerGraph(VIS_BARS, false).find(":colors=0xC08A22|0xC08A22,format=rgb0 [vo]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_WAVES, false).find(":colors=0xC08A22|0xC08A22,format=rgb0 [vo]") != std::string::npos, true);
	CHECK_EQ(visualizerGraph(VIS_SPECTRUM, false).find(",fps="), std::string::npos);	// its own fps= only
	// the styles retired for the simple ones (2026-11-19): a saved one reads as its replacement, written back as it
	// (a replacement since commented out of the final ten, Dots or Steps: Peaks)
	{
		const std::pair<const char*, int> retired[] = {{"circle", VIS_MIRROR}, {"bubble-tea", VIS_PEAKS_BANANA}, {"sound-garden", VIS_HORIZON},
			{"area", VIS_HORIZON}, {"long-cat", VIS_PEAKS_BANANA}, {"radial", VIS_PEAKS_BANANA}};
		const int repl[] = {VIS_MIRROR, VIS_DOTS, VIS_HORIZON, VIS_HORIZON, VIS_STEPS, VIS_STEPS};
		const char* ids[] = {"mirror-bars", "peaks-yellow", "horizon", "horizon", "peaks-yellow", "peaks-yellow"};
		const int olds[] = {VIS_CIRCLE, VIS_BOBA, VIS_GARDEN, VIS_AREA, VIS_LONGCAT, VIS_RADIAL};
		for (int i = 0; i < 6; i++)
		{
			Settings r = parseSettings(std::string("visualizer = ") + retired[i].first + "\n");
			CHECK_EQ(r.visualizer, retired[i].second);
			CHECK_EQ(serializeSettings(r).find(std::string("visualizer = ") + ids[i] + "\n") != std::string::npos, true);
			CHECK_EQ(parseSettings(std::string("visualizer = ") + ids[i] + "\n").visualizer, retired[i].second);
			CHECK_EQ(visualizerReplacement(olds[i]), repl[i]);
			CHECK_EQ(visualizerOnGround(retired[i].second), true);
		}
		for (int v : {VIS_BARCODE, VIS_RINGS}) CHECK_EQ(visualizerOnGround(v), true);
		CHECK_EQ(std::string(visualizerLabel(VIS_BARCODE)) + "," + visualizerLabel(VIS_RINGS), std::string("Barcode,Rings"));
		// dropped from the final list (2026-11-19), and the older ids that had become them: read as Peaks
		for (const char* id : {"wave", "levels", "campfire", "bunny-hop", "fishbowl", "vibing-cat", "popcorn-machine", "music-box", "jellyfish"})
		{
			CHECK_EQ(parseSettings(std::string("visualizer = ") + id + "\n").visualizer, (int)VIS_PEAKS_BANANA);
			CHECK_EQ(serializeSettings(parseSettings(std::string("visualizer = ") + id + "\n")).find("visualizer = peaks-yellow\n") != std::string::npos, true);
		}
		for (int v : {VIS_WAVE, VIS_LEVELS, VIS_FIRE, VIS_BUNNY, VIS_FISHBOWL, VIS_CAT, VIS_POPCORN})
			CHECK_EQ(visualizerGraph(v, true, "/tmp/x") == visualizerGraph(VIS_PEAKS_BANANA, true, "/tmp/x"), true);
		// Tube man: commented out of the final ten (its code kept): Peaks
		CHECK_EQ(parseSettings("visualizer = tube-man\n").visualizer, (int)VIS_PEAKS_BANANA);
	}
	// Peaks: read and written back by its id; Timeline (its first form) reads as Peaks
	CHECK_EQ(parseSettings("visualizer = peaks\n").visualizer, (int)VIS_PEAKS_BANANA);
	CHECK_EQ(parseSettings("visualizer = timeline\n").visualizer, (int)VIS_PEAKS_BANANA);
	{
		Settings t;
		t.visualizer = VIS_PEAKS;
		CHECK_EQ(serializeSettings(t).find("visualizer = peaks\n") != std::string::npos, true);
		CHECK_EQ(parseSettings(serializeSettings(t)).visualizer, (int)VIS_PEAKS_BANANA);
		CHECK_EQ(std::string(visualizerLabel(VIS_PEAKS)), std::string("Peaks"));
		std::string v = visualizerGraph(VIS_PEAKS, false), a = visualizerGraph(VIS_PEAKS, true);
		for (const std::string& g : {v, a})
		{
			CHECK_EQ(g.find("[a] aformat=sample_rates=44100|48000:channel_layouts=mono,showfreqs=s=72x256:") != std::string::npos, true);
			CHECK_EQ(g.find("colors=white,crop=64:256:0:0,scale=64:1") != std::string::npos, true);	// the top 8 (16-24 kHz) cut off
			CHECK_EQ(g.find("lagfun=decay=") != std::string::npos, true);	// the caps' fall
			CHECK_EQ(g.find("loop=") == std::string::npos && g.find("colorkey") == std::string::npos, true);
			CHECK_EQ(g.find("rgb"), std::string::npos);	// YUV throughout: no picture converted from RGB each frame
		}
		// drawn at half size in YUV (the chroma's size), only the luma scaled up, nearest; the grid's lines after
		CHECK_EQ(v.find("[pky] scale=640:480:flags=neighbor [pkY]") != std::string::npos, true);
		CHECK_EQ(v.find("[pkY] [pkU] [pkW] mergeplanes=0x001020:yuv420p,drawbox=x=0:y=96:") != std::string::npos, true);
		CHECK_EQ(v.rfind(":c=white@0.1:t=fill [vo]") == v.size() - std::string(":c=white@0.1:t=fill [vo]").size(), true);
		// over the art: no alpha nor overlay, the art's planes kept where nothing's drawn; no grid
		CHECK_EQ(a.find("crop=640:200:0:280,extractplanes=y+u+v [pkay] [pkau] [pkav]") != std::string::npos, true);
		CHECK_EQ(a.find("[pkY] [pkU] [pkW] mergeplanes=0x001020:yuv420p [strip]; [top] [strip] vstack [vo]") != std::string::npos, true);
		CHECK_EQ(a.find("overlay") == std::string::npos && a.find("drawbox") == std::string::npos, true);
	}
	// Bars, Waves and Spectrum: retired (graphs kept); a setting naming one reads, and is written back, as Peaks
	for (const char* id : {"bars", "waves", "spectrum"})
	{
		CHECK_EQ(parseSettings(std::string("visualizer = ") + id + "\n").visualizer, (int)VIS_PEAKS_BANANA);
		CHECK_EQ(parseSettings(std::string("audio-display = ") + id + "\n").visualizer, (int)VIS_PEAKS_BANANA);
		CHECK_EQ(serializeSettings(parseSettings(std::string("visualizer = ") + id + "\n")).find("visualizer = peaks-yellow\n") != std::string::npos, true);
	}
	CHECK_EQ(Settings().visualizer, (int)VIS_RIBBON);
	// the visualizers' frame rate: 45 by default, 30/45/60 kept, anything else ignored, and it round-trips
	CHECK_EQ(Settings().vizFps, 45);
	CHECK_EQ(parseSettings("visualizer-fps = 60\n").vizFps, 60);
	CHECK_EQ(parseSettings("visualizer-fps = 30\n").vizFps, 30);
	CHECK_EQ(parseSettings("visualizer-fps = 50\n").vizFps, 45);
	CHECK_EQ(parseSettings(serializeSettings(parseSettings("visualizer-fps = 60\n"))).vizFps, 60);
	// Song info on top is gone (the lines always show): a saved line is read as nothing and not written back
	CHECK_EQ(serializeSettings(parseSettings("song-info = on\nvisualizer-fps = 60\n")).find("song-info"), std::string::npos);
	CHECK_EQ(parseSettings("song-info = on\nvisualizer-fps = 60\n").vizFps, 60);
	// Peaks (VIS_PEAKS_BANANA) is the default and the Peaks offered; the coral VIS_PEAKS is kept but no longer offered, so
	// a saved choice of it reads as VIS_PEAKS_BANANA (as Hi-fi LED, Synthwave, Banana stack and Heartbeat)
	for (const char* id : {"peaks", "led", "synthwave", "banana-stack", "heartbeat", "oscilloscope", "turntable", "disco-ball"})
		CHECK_EQ(parseSettings(std::string("visualizer = ") + id + "\n").visualizer, (int)VIS_PEAKS_BANANA);
	CHECK_EQ(std::string(visualizerLabel(VIS_PEAKS_BANANA)), std::string("Peaks"));
	CHECK_EQ(visualizerGraph(VIS_PEAKS_BANANA, false) != visualizerGraph(VIS_PEAKS, false), true);
	CHECK_EQ(visualizerGraph(VIS_PEAKS_BANANA, true) != visualizerGraph(VIS_PEAKS, true), true);
	CHECK_EQ(visualizerGraph(VIS_PEAKS_BANANA, false).find("lagfun=decay=") != std::string::npos, true);
	// the cycle: the offered ones (VIS_SHOWN), Peaks first; from one not offered as from Peaks
	{
		// the owner's final ten (2026-11-19) and the five fun ones, in its order, round
		const int order[] = {VIS_PEAKS_BANANA, VIS_RIBBON, VIS_MIRROR, VIS_FADERS, VIS_HORIZON, VIS_GRID, VIS_STARFIELD, VIS_STRINGS,
			VIS_HELIX, VIS_SPARKS, VIS_BOUNCY, VIS_ROCKET, VIS_LANTERNS, VIS_MOON, VIS_DANCE};
		for (int i = 0; i < 15; i++)
		{
			CHECK_EQ(stepVisualizer(order[i], 1), order[(i + 1) % 15]);
			CHECK_EQ(stepVisualizer(order[(i + 1) % 15], -1), order[i]);
		}
		// the new ids, kept by their words
		for (const char* id : {"ribbon", "grid", "starfield", "strings", "helix", "sparks", "bouncy-keys", "rocket", "lanterns", "sleepy-moon", "dance-line"})
		{
			const int v = parseSettings(std::string("visualizer = ") + id + "\n").visualizer;
			CHECK(v >= VIS_RIBBON && v <= VIS_DANCE);
			CHECK_EQ(parseSettings(serializeSettings(parseSettings(std::string("visualizer = ") + id + "\n"))).visualizer, v);
		}
		// the ones commented out of the list (their code kept) and the older retired ones read as Peaks
		for (const char* id : {"night-city", "aurora", "dots", "steps", "barcode", "rings", "banana-dancer", "pixel-sea", "jelly-wobble",
				 "washing-machine", "tube-man", "bubble-tea", "long-cat", "radial"})
			CHECK_EQ(parseSettings(std::string("visualizer = ") + id + "\n").visualizer, (int)VIS_PEAKS_BANANA);
		// a graph wanted for one of the six (no graph of its own): Peaks'
		CHECK_EQ(visualizerGraph(VIS_SPARKS, false), visualizerGraph(VIS_PEAKS_BANANA, false));
	}
	CHECK_EQ(stepVisualizer(VIS_SPECTRUM, 1), (int)VIS_RIBBON);
	CHECK_EQ(stepVisualizer(VIS_PEAKS, 1), (int)VIS_RIBBON);
	// Lite (the player-drawn style) was removed for now: a saved choice of it reads as Peaks
	CHECK_EQ(parseSettings("visualizer = lite\n").visualizer, (int)VIS_PEAKS_BANANA);
	{
		unsigned long long seen = 0;
		for (int i = 0, v = VIS_PEAKS_BANANA; i < VIS_SHOWN_COUNT; i++, v = stepVisualizer(v, 1)) seen |= 1ull << v;
		unsigned long long want = 0;
		for (int v : VIS_SHOWN) want |= 1ull << v;
		CHECK_EQ(VIS_SHOWN_COUNT, 15);
		CHECK_EQ(seen, want);
	}
	// Faders and Lanterns: by their ids and named; the replaced styles' saved ids (Pocket console, Rain check) still
	// load as them, in their places, and are written back under the new ids
	CHECK_EQ(parseSettings("visualizer = faders\n").visualizer, (int)VIS_FADERS);
	CHECK_EQ(parseSettings("visualizer = pocket\n").visualizer, (int)VIS_FADERS);
	{
		const Settings s = parseSettings("visualizer = pocket\n");
		CHECK_EQ(s.visualizer, (int)VIS_FADERS);
		CHECK(serializeSettings(s).find("visualizer = faders") != std::string::npos);
	}
	CHECK_EQ(std::string(visualizerLabel(VIS_FADERS)), std::string("Faders"));
	CHECK_EQ(parseSettings("visualizer = lanterns\n").visualizer, (int)VIS_LANTERNS);
	CHECK_EQ(parseSettings("visualizer = rain-check\n").visualizer, (int)VIS_LANTERNS);
	CHECK_EQ(parseSettings(serializeSettings(parseSettings("visualizer = rain-check\n"))).visualizer, (int)VIS_LANTERNS);
	CHECK_EQ(std::string(visualizerLabel(VIS_LANTERNS)), std::string("Lanterns"));
	// no graph of their own (drawn by the player): as Peaks where one is wanted, alone and over the art
	CHECK_EQ(visualizerGraph(VIS_FADERS, false), visualizerGraph(VIS_PEAKS_BANANA, false));
	CHECK_EQ(visualizerGraph(VIS_FADERS, true), visualizerGraph(VIS_PEAKS_BANANA, true));
	CHECK_EQ(visualizerGraph(VIS_LANTERNS, false), visualizerGraph(VIS_PEAKS_BANANA, false));
	CHECK_EQ(visualizerGraph(VIS_LANTERNS, true), visualizerGraph(VIS_PEAKS_BANANA, true));
	CHECK_EQ(std::string(loopLabel(LOOP_ALL)), std::string("Loop all"));
	// the setting before 0.1.1, carried over
	Settings old = parseSettings("audio-display = cover-bars\n");
	CHECK_EQ(old.musicShow == SHOW_BOTH && old.visualizer == VIS_PEAKS_BANANA, true);
	old = parseSettings("audio-display = waves\n");
	CHECK_EQ(old.musicShow == SHOW_VIS && old.visualizer == VIS_PEAKS_BANANA, true);
	CHECK_EQ(parseSettings("audio-display = auto\n").musicShow, (int)SHOW_ART);
	CHECK_EQ(parseSettings(serializeSettings(d)).keepHistory, true);
	CHECK_EQ(parseSettings("keep-history = no\n").keepHistory, false);
	CHECK_EQ(d.keepNetHistory, true);	// network files in Recent: on by default
	CHECK_EQ(parseSettings("keep-network-history = no\n").keepNetHistory, false);
	CHECK_EQ(d.mangaMode, MANGA_STRIP);	// the manga reader: a strip read down (the owner's default)
	CHECK_EQ(parseSettings("manga-mode = strip\n").mangaMode, MANGA_STRIP);
	CHECK_EQ(d.mangaHinge, 36);
	CHECK_EQ(parseSettings("manga-hinge = 20\n").mangaHinge, 20);
	CHECK_EQ(parseSettings("manga-hinge = 999\n").mangaHinge, 36);
	CHECK_EQ(parseSettings(serializeSettings(parseSettings("manga-hinge = 12\n"))).mangaHinge, 12);
	// fullscreen: the first open's tip seen, and a chapter opening on both panels
	CHECK_EQ(d.mangaFullSeen, false);
	CHECK_EQ(parseSettings("manga-full-seen = yes\n").mangaFullSeen, true);
	CHECK_EQ(d.mangaOpenFull, true);
	CHECK_EQ(parseSettings("manga-open-full = no\n").mangaOpenFull, false);
	Settings fs;
	fs.mangaFullSeen = true;
	fs.mangaOpenFull = true;
	CHECK_EQ(serializeSettings(fs).find("manga-full-seen = yes\n") != std::string::npos, true);
	CHECK_EQ(serializeSettings(fs).find("manga-open-full = yes\n") != std::string::npos, true);
	CHECK_EQ(parseSettings(serializeSettings(fs)).mangaFullSeen, true);
	CHECK_EQ(parseSettings(serializeSettings(fs)).mangaOpenFull, true);
	CHECK_EQ(parseSettings("manga-mode = sideways\n").mangaMode, MANGA_STRIP);
	// the Manga group's other rows: fit, swap, preload, cache, adult sources, history, Recent
	CHECK_EQ(d.mangaFit, MANGA_FIT_PAGE);
	CHECK_EQ(parseSettings("manga-fit = width\n").mangaFit, MANGA_FIT_WIDTH);
	CHECK_EQ(parseSettings("manga-fit = fill\n").mangaFit, MANGA_FIT_FILL);
	CHECK_EQ(parseSettings("manga-fit = sideways\n").mangaFit, MANGA_FIT_PAGE);
	Settings mf;
	mf.mangaFit = MANGA_FIT_FILL;
	CHECK_EQ(parseSettings(serializeSettings(mf)).mangaFit, MANGA_FIT_FILL);
	CHECK_EQ(d.mangaSwapLR, false);
	CHECK_EQ(parseSettings("manga-swap-lr = yes\n").mangaSwapLR, true);
	Settings sw;
	sw.mangaSwapLR = true;
	CHECK_EQ(parseSettings(serializeSettings(sw)).mangaSwapLR, true);
	CHECK_EQ(d.mangaPreload, MANGA_PRELOAD_DEFAULT);
	CHECK_EQ(d.mangaPreload, 3);
	CHECK_EQ(parseSettings("manga-preload = 2\n").mangaPreload, 2);
	CHECK_EQ(parseSettings("manga-preload = 6\n").mangaPreload, 6);
	CHECK_EQ(parseSettings("manga-preload = 5\n").mangaPreload, MANGA_PRELOAD_DEFAULT);
	Settings pl6;
	pl6.mangaPreload = 6;
	CHECK_EQ(parseSettings(serializeSettings(pl6)).mangaPreload, 6);
	CHECK_EQ(stepMangaPreload(2, 1), 3);
	CHECK_EQ(stepMangaPreload(3, 1), 6);
	CHECK_EQ(stepMangaPreload(6, 1), 2);
	CHECK_EQ(stepMangaPreload(2, -1), 6);
	CHECK_EQ(d.mangaCacheSize, MANGA_CACHE_DEFAULT);
	CHECK_EQ(parseSettings("manga-cache = 100m\n").mangaCacheSize, 0);
	CHECK_EQ(parseSettings("manga-cache = 1g\n").mangaCacheSize, 2);
	CHECK_EQ(parseSettings("manga-cache = 2g\n").mangaCacheSize, MANGA_CACHE_DEFAULT);
	Settings mc;
	mc.mangaCacheSize = 2;
	CHECK_EQ(parseSettings(serializeSettings(mc)).mangaCacheSize, 2);
	CHECK_EQ(mangaCacheBytes(0), (uint64_t)100 * 1024 * 1024);
	CHECK_EQ(mangaCacheBytes(1), (uint64_t)300 * 1024 * 1024);
	CHECK_EQ(mangaCacheBytes(2), (uint64_t)1024 * 1024 * 1024);
	CHECK_EQ(d.mangaAdult, false);
	CHECK_EQ(parseSettings("manga-adult = yes\n").mangaAdult, true);
	CHECK_EQ(d.mangaHistory, true);
	CHECK_EQ(parseSettings("manga-history = no\n").mangaHistory, false);
	Settings mh;
	mh.mangaHistory = false;
	CHECK_EQ(parseSettings(serializeSettings(mh)).mangaHistory, false);
	CHECK_EQ(d.mangaRecent, true);
	CHECK_EQ(parseSettings("manga-recent = no\n").mangaRecent, false);
	Settings mr;
	mr.mangaRecent = false;
	CHECK_EQ(parseSettings(serializeSettings(mr)).mangaRecent, false);
	CHECK_EQ(parseSettings(serializeSettings(d)).keepNetHistory, true);
	CHECK_EQ(parseSettings("remember-folder = yes\n").rememberFolder, true);
	// the clock: 24-hour unless set; its three values kept; anything else the default
	CHECK_EQ(d.clock, (int)CLOCK_24);
	CHECK_EQ(parseSettings("clock = 12h\n").clock, (int)CLOCK_12);
	CHECK_EQ(parseSettings("clock = off\n").clock, (int)CLOCK_OFF);
	CHECK_EQ(parseSettings("clock = sundial\n").clock, (int)CLOCK_24);
	Settings c12;
	c12.clock = CLOCK_12;
	CHECK_EQ(parseSettings(serializeSettings(c12)).clock, (int)CLOCK_12);
	// Screen off after: 30 s unless said; never = 0 seconds; a value it doesn't know keeps the default
	CHECK_EQ(d.screenOffAfter, (int)SOFF_30);
	CHECK_EQ(parseSettings("screen-off = never\n").screenOffAfter, (int)SOFF_NEVER);
	CHECK_EQ(parseSettings("screen-off = 2m\n").screenOffAfter, (int)SOFF_120);
	// a video's own timer (issue #5): Never by default, kept apart from a song's
	CHECK_EQ(d.screenOffVideo, (int)SOFF_30);
	CHECK_EQ(parseSettings("screen-off-video = 1m\n").screenOffVideo, (int)SOFF_60);
	CHECK_EQ(parseSettings("screen-off-video = 1m\n").screenOffAfter, (int)SOFF_30);
	{
		Settings v;
		v.screenOffVideo = SOFF_300;
		CHECK_EQ(parseSettings(serializeSettings(v)).screenOffVideo, (int)SOFF_300);
	}
	CHECK_EQ(parseSettings("screen-off = 3h\n").screenOffAfter, (int)SOFF_30);
	CHECK_EQ(screenOffSeconds(SOFF_NEVER), 0);
	CHECK_EQ(screenOffSeconds(SOFF_300), 300);
	Settings s5;
	s5.screenOffAfter = SOFF_300;
	CHECK_EQ(parseSettings(serializeSettings(s5)).screenOffAfter, (int)SOFF_300);
}

static void testClock()
{
	CHECK_EQ(formatClock(0, 5, false), std::string("0:05"));
	CHECK_EQ(formatClock(12, 0, false), std::string("12:00"));
	CHECK_EQ(formatClock(23, 59, false), std::string("23:59"));
	CHECK_EQ(formatClock(0, 5, true), std::string("12:05 AM"));
	CHECK_EQ(formatClock(12, 0, true), std::string("12:00 PM"));
	CHECK_EQ(formatClock(23, 59, true), std::string("11:59 PM"));
	CHECK_EQ(formatClock(14, 32, true), std::string("2:32 PM"));
}

// a book's one place (bookplace.h, docs/redesign/web-books.md §4): last turn wins, and only a place read on unseen
// (the base is stale, and the stored one went elsewhere) is a conflict
static void testBookPlace()
{
	PlaceWrite w;
	w.path = "/sd/Books/a.epub";
	w.kind = PLACE_TEXT;
	w.position = (double)((3ull << 32) | 7);
	w.share = 0.25;
	w.by = "Safari\ton iPhone";
	w.when = 1000;
	ResumeEntry out;
	// none stored: written, rev 1, the writer's name cleaned
	CHECK_EQ(mergePlace(nullptr, w, out) == PlaceVerdict::Written, true);
	CHECK_EQ(out.rev, (uint64_t)1);
	CHECK_EQ(out.by, std::string("Safari on iPhone"));
	CHECK_EQ((uint64_t)out.position, (3ull << 32) | 7);
	ResumeEntry stored = out;
	// the base read: written over it
	w.base = 1;
	w.position = (double)((3ull << 32) | 9);
	CHECK_EQ(mergePlace(&stored, w, out) == PlaceVerdict::Written, true);
	CHECK_EQ(out.rev, (uint64_t)2);
	stored = out;
	// the handheld turned meanwhile (rev 3): a write from base 2 to the same block is nothing to do
	ResumeEntry hh = stored;
	hh.position = (double)((4ull << 32) | 1);
	hh = stampPlace(&stored, hh, "the handheld", 1100);
	CHECK_EQ(hh.rev, (uint64_t)3);
	CHECK_EQ(hh.by, std::string("the handheld"));
	w.base = 2;
	w.position = (double)((4ull << 32) | 1);
	CHECK_EQ(mergePlace(&hh, w, out) == PlaceVerdict::Same, true);
	CHECK_EQ(out.rev, (uint64_t)3);
	// elsewhere: a conflict, the stored one back; forced: written
	w.position = (double)((5ull << 32) | 0);
	CHECK_EQ(mergePlace(&hh, w, out) == PlaceVerdict::Conflict, true);
	CHECK_EQ(out.rev, (uint64_t)3);
	w.force = true;
	CHECK_EQ(mergePlace(&hh, w, out) == PlaceVerdict::Written, true);
	CHECK_EQ(out.rev, (uint64_t)4);
	// a place kept before the web (rev 0) takes a browser's first write from base 0
	ResumeEntry old;
	old.path = w.path;
	old.aid = PLACE_PAGES;
	old.position = 4;
	old.duration = 20;
	PlaceWrite pw;
	pw.path = w.path;
	pw.kind = PLACE_PAGES;
	pw.position = 5;
	pw.share = 20;
	CHECK_EQ(mergePlace(&old, pw, out) == PlaceVerdict::Written, true);
	// rev, when and by survive the store's file (a #place line); a name too long is cut on a character
	ResumeStore st;
	st.put(out);
	ResumeStore back;
	back.parse(st.serialize());
	const ResumeEntry* e = back.find(w.path);
	CHECK_EQ(e && e->rev == 1 && e->by == "Browser" && e->position == 5 && e->duration == 20, true);
	CHECK_EQ(back.serialize(), st.serialize());
	CHECK_EQ(placeWriter(std::string(39, 'a') + "\xc3\xa9"), std::string(39, 'a'));
}

// the Picture sheet's looks (picturelook.h): strength to the shader's numbers, panel pixels, a refused shader
static void testPictureLook()
{
	CHECK_EQ(clampLookStrength(0), 10);
	CHECK_EQ(clampLookStrength(64), 60);
	CHECK_EQ(clampLookStrength(250), 100);
	CHECK_EQ(stepLookStrength(100, 1), 100);
	CHECK_EQ(stepLookStrength(10, -1), 10);
	CHECK_EQ(stepLookStrength(60, -1), 50);
	// lines in the panel's pixels: 2 on the RG DS, 3 on the Plus
	CHECK_EQ(lookLineUnit(480), 2);
	CHECK_EQ(lookLineUnit(768), 3);
	// one shader file per (look, strength, unit): the bundled mpv's renderer has no //!PARAM
	CHECK_EQ(lookShader(LOOK_OFF, 60, 2), "");
	CHECK_EQ(lookShaderName(LOOK_OFF, 60, 2), "");
	CHECK_EQ(lookShaderName(LOOK_SCANLINES, 64, 2), "scanlines-60-u2.glsl");
	CHECK(lookShaderName(LOOK_SVIDEO, 60, 3) != lookShaderName(LOOK_SVIDEO, 60, 2));
	for (int look = LOOK_SHARPEN; look < PICTURE_LOOKS; look++)
	{
		std::string sh = lookShader(look, 60, 2);
		CHECK(sh.rfind("//!HOOK OUTPUT\n//!BIND HOOKED\n", 0) == 0);	// (at the panel's pixels)
		CHECK(sh.find("PARAM") == std::string::npos);
		CHECK(sh.find("Gather") == std::string::npos && sh.find("COMPUTE") == std::string::npos);
		CHECK(sh.find("vec4 hook()") != std::string::npos);
	}
	// Scanlines: one tap in the pixel's own place (film stays sharp), the rows' weights chosen by panel row, `unit`
	// rows a line (2 on 480, 3 on 768) with the last the gap; the gain capped by the brightest channel, never min(c, 1)
	std::string scan = lookShader(LOOK_SCANLINES, 60, 2);
	CHECK(scan.find("HOOKED_pt") == std::string::npos);	// (no taps across or down)
	CHECK(scan.find("mod(floor(gl_FragCoord.y), 2.0)") != std::string::npos);
	CHECK(scan.find("min(c, 1.0)") == std::string::npos && scan.find("1.0 / max(max(c.r") != std::string::npos);
	CHECK(scan.find("Lottes") == std::string::npos);
	std::string scan3 = lookShader(LOOK_SCANLINES, 60, 3);
	CHECK(scan3.find("mod(floor(gl_FragCoord.y), 3.0)") != std::string::npos);
	CHECK(scan3.find("row < 0.5 ? 0.8") != std::string::npos && scan3.find("row < 1.5 ? 0.8") != std::string::npos);
	CHECK(scan3.find(": 0.1192;") != std::string::npos);	// (the gap row at 60%: 60% darker in the picture's gamma)
	CHECK(lookShader(LOOK_SCANLINES, 100, 3).find(": 0.0200;") != std::string::npos);
	CHECK(lookShader(LOOK_SCANLINES, 100, 2).find("vec3(1.0, 0.750, 0.750)") != std::string::npos);	// (a light grille)
	// S-Video: chroma blurred over 7 binomial taps (an edge's colour runs about 3% of the width at 100%), the luma a
	// little soft, the same kind of scan lines (each row its own colour, so they show) lighter and with no grille
	std::string sv = lookShader(LOOK_SVIDEO, 100, 3);
	CHECK(sv.find("dc = vec2(0.00980, 0.0)") != std::string::npos);
	CHECK(lookShader(LOOK_SVIDEO, 10, 2).find("dc = vec2(0.00282, 0.0)") != std::string::npos);
	CHECK(sv.find("3.0 * dc") != std::string::npos && sv.find("/ 64.0") != std::string::npos);
	CHECK(sv.find("vec3(0.596, -0.274, -0.322)") != std::string::npos);	// (YIQ)
	CHECK(sv.find("mod(floor(gl_FragCoord.y), 3.0)") != std::string::npos && sv.find("gl_FragCoord.x") == std::string::npos);
	CHECK(sv.find("cos") == std::string::npos && sv.find("FrameCount") == std::string::npos);	// (no carrier: no dot crawl)
	// a saved LCD grid (the look S-Video replaced) comes back as S-Video
	CHECK_EQ(pictureLookFromId("lcd-grid"), (int)LOOK_SVIDEO);
	CHECK_EQ(std::string(pictureLookId(LOOK_SVIDEO)), "svideo");
	{
		ResumeStore now, old;
		ResumeEntry v;
		v.path = "/v/a.mkv";
		now.put(v);
		now.setLook(v.path, LOOK_SVIDEO, 40);
		std::string text = now.serialize();
		text.replace(text.find("#look\tsvideo"), 12, "#look\tlcd-grid");
		old.parse(text);
		CHECK(old.find(v.path) && old.find(v.path)->look == (int)LOOK_SVIDEO);
		Settings st;
		st.pictureLook = LOOK_SVIDEO;
		std::string conf = serializeSettings(st);
		conf.replace(conf.find("= svideo"), 8, "= lcd-grid");
		CHECK_EQ(parseSettings(conf).pictureLook, (int)LOOK_SVIDEO);
	}
	CHECK(lookShader(LOOK_SHARPEN, 60, 2).find("0.900 * d") != std::string::npos);
	CHECK(lookShader(LOOK_SOFTEN, 10, 2).find("mix(c.rgb, blur, 0.090)") != std::string::npos);
	CHECK(lookShader(LOOK_RETRO, 50, 2).find("y * 0.900 + 0.035") != std::string::npos);
	// a shader mpv refused: a parse error or a compile log at error level; a warning is not
	CHECK(isShaderRejection("error", "fragment shader compile log (status=0):\n"));
	CHECK(isShaderRejection("error", "Unrecognized command 'PARAM'!\n"));
	CHECK(!isShaderRejection("warn", "fragment shader compile log (status=1):\n"));
	CHECK(!isShaderRejection("error", "Failed to open file\n"));
	CHECK_EQ(pictureLookFromId(pictureLookId(LOOK_SVIDEO)), (int)LOOK_SVIDEO);
	CHECK_EQ(pictureLookFromId("crt"), -1);
	// a file's own look: kept with its entry, made for a file without one, taken away again, and kept through a move
	ResumeStore r;
	ResumeEntry a;
	a.path = "/data/roms/videos/old game.mkv";
	a.position = 100;
	r.put(a);
	r.setLook(a.path, LOOK_SVIDEO, 40);
	r.setLook("/data/roms/videos/new.mp4", LOOK_RETRO, 80);
	ResumeStore b;
	b.parse(r.serialize());
	CHECK_EQ(b.find(a.path)->look, (int)LOOK_SVIDEO);
	CHECK_EQ(b.find(a.path)->lookStrength, 40);
	CHECK_EQ(b.find(a.path)->position, 100.0);
	CHECK_EQ(b.find("/data/roms/videos/new.mp4")->look, (int)LOOK_RETRO);
	b.setLook(a.path, -1, 0);
	ResumeStore c;
	c.parse(b.serialize());
	CHECK_EQ(c.find(a.path)->look, -1);
	CHECK(c.serialize().find("#look\tsvideo") == std::string::npos);
	c.setLook("/nowhere.mkv", -1, 0);	// (none of its own and no entry: nothing made)
	CHECK(c.find("/nowhere.mkv") == nullptr);
	CHECK(c.moved("/data/roms/videos", "/data/roms/films"));
	CHECK_EQ(c.find("/data/roms/films/new.mp4")->look, (int)LOOK_RETRO);
	// the sheet's cursor: sizes, the looks four to a row, Strength (passed over for Off), Use for, Adjust
	lay::PicturePage d = lay::picturePage(PICTURE_LOOKS);
	CHECK_EQ(d.count(), 12);
	CHECK(d.sheet.box.h <= lay::SHEET_MAX);
	CHECK(d.adjust.y + d.adjust.h <= d.sheet.hints.y);
	CHECK_EQ(lay::pictureMove(d, 0, lay::Dir::Left, true), 0);
	CHECK_EQ(lay::pictureMove(d, 0, lay::Dir::Down, true), d.lookAt(LOOK_OFF));
	CHECK_EQ(lay::pictureMove(d, d.lookAt(LOOK_SCANLINES), lay::Dir::Right, true), d.lookAt(LOOK_SVIDEO));	// (runs on)
	CHECK_EQ(lay::pictureMove(d, d.lookAt(LOOK_RETRO), lay::Dir::Right, true), d.lookAt(LOOK_RETRO));
	CHECK_EQ(lay::pictureMove(d, d.lookAt(LOOK_SVIDEO), lay::Dir::Up, true), d.lookAt(LOOK_OFF));
	CHECK_EQ(lay::pictureMove(d, d.lookAt(LOOK_SVIDEO), lay::Dir::Down, true), d.strengthAt());
	CHECK_EQ(lay::pictureMove(d, d.lookAt(LOOK_SVIDEO), lay::Dir::Down, false), d.useForAt());
	CHECK_EQ(lay::pictureMove(d, d.strengthAt(), lay::Dir::Right, true), d.strengthAt());	// (sets, doesn't move)
	CHECK_EQ(lay::pictureMove(d, d.adjustAt(), lay::Dir::Down, true), d.adjustAt());
	CHECK_EQ(lay::pictureAt(d, d.useOne.x + 2, d.useOne.y + 2), d.useForAt());
	CHECK_EQ(lay::pictureAt(d, 2, d.sheet.box.y + 2), -1);
	// the looks switched off (picturelook.h): the sizes and Adjust only, the sheet closed up
	lay::PicturePage off = lay::picturePage(0, false);
	CHECK_EQ(off.count(), 4);
	CHECK(off.sheet.box.h < d.sheet.box.h && off.adjust.y + off.adjust.h <= off.sheet.hints.y);
	CHECK_EQ(lay::pictureMove(off, 1, lay::Dir::Down, false), off.adjustAt());
	CHECK_EQ(lay::pictureMove(off, off.adjustAt(), lay::Dir::Up, false), 1);
	CHECK_EQ(lay::pictureAt(off, off.adjust.x + 2, off.adjust.y + 2), off.adjustAt());
	if (!PICTURE_LOOKS_ENABLED) CHECK(lay::picturePage(PICTURE_LOOKS, PICTURE_LOOKS_ENABLED).count() == 4);
}

static void testResume()
{
	ResumeStore r;
	ResumeEntry a;
	a.path = "/data/roms/videos/Show/ep 1.mkv";
	a.position = 754.5;
	a.aid = 2;
	a.sid = 0;
	r.put(a);
	ResumeEntry b;
	b.path = "/data/roms/videos/tab\there.mp4";	// a tab in the name survives: the path is last
	b.sid = 3;
	b.duration = 52.25;
	r.put(b);
	r.lastAudioLang = "jpn";
	r.lastFolder = "/data/roms/videos/Show";
	r.lastSubOff = true;

	ResumeStore back;
	back.parse(r.serialize());
	const ResumeEntry* e = back.find(a.path);
	CHECK_EQ(e != nullptr, true);
	if (e)
	{
		CHECK_EQ(e->position, 754.5);
		CHECK_EQ(e->aid, (int64_t)2);
		CHECK_EQ(e->sid, (int64_t)0);
	}
	e = back.find(b.path);
	CHECK_EQ(e != nullptr && e->position < 0 && e->aid == -1 && e->sid == 3, true);
	CHECK_EQ(e ? e->duration : 0, 52.25);	// its length: a #duration line, after its own
	e = back.find(a.path);
	CHECK_EQ(e ? e->duration : 0, -1.0);	// none known: none written
	CHECK_EQ(back.serialize(), r.serialize());
	{
		// a length with no entry before it is left out (and a broken line); after its entry, further down, it counts
		ResumeStore old;
		old.parse("#duration\t30.000\t/v/x.mkv\n12.000\t-1\t-1\t/v/x.mkv\n#duration\tbad\n");
		CHECK_EQ(old.all().size(), (size_t)1);
		CHECK_EQ(old.find("/v/x.mkv") ? old.find("/v/x.mkv")->duration : 0, -1.0);
		old.parse("12.000\t-1\t-1\t/v/x.mkv\n5.000\t-1\t-1\t/v/y.mkv\n#duration\t30.000\t/v/x.mkv\n");
		CHECK_EQ(old.find("/v/x.mkv") ? old.find("/v/x.mkv")->duration : 0, 30.0);
		CHECK_EQ(old.find("/v/y.mkv") ? old.find("/v/y.mkv")->duration : 0, -1.0);
	}
	CHECK_EQ(back.lastAudioLang, std::string("jpn"));
	CHECK_EQ(back.lastSubOff, true);
	CHECK_EQ(back.lastFolder, std::string("/data/roms/videos/Show"));
	CHECK_EQ(back.all().size(), (size_t)2);

	// put again: replaced, not added
	a.position = 10;
	back.put(a);
	CHECK_EQ(back.find(a.path)->position, 10.0);
	for (int i = 0; i < 400; i++)
	{
		ResumeEntry x;
		x.path = "/v/" + std::to_string(i);
		back.put(x);
	}
	CHECK_EQ(back.find("/v/399") != nullptr, true);
	CHECK_EQ(back.find(a.path) == nullptr, true);	// the oldest went

	CHECK_EQ(worthResuming(2, 1000), false);	// the first seconds
	CHECK_EQ(worthResuming(500, 1000), true);
	CHECK_EQ(worthResuming(990, 1000), false);	// the credits
	{
		// Recent's progress: a kept place, none (played), a song (always played), unknown length
		ResumeEntry e;
		e.position = 250; e.duration = 1000;
		RecentProgress r = recentProgress(&e, false);
		CHECK_EQ(r.played, false); CHECK_EQ(r.position, 250.0); CHECK_EQ(r.frac, 0.25);
		r = recentProgress(&e, true);
		CHECK_EQ(r.played, true); CHECK_EQ(r.position, -1.0); CHECK_EQ(r.frac, 1.0); CHECK_EQ(r.duration, 1000.0);
		e.position = -1;
		CHECK_EQ(recentProgress(&e, false).played, true);
		e.position = 30; e.duration = -1;
		r = recentProgress(&e, false);
		CHECK_EQ(r.played, false); CHECK_EQ(r.frac, 0.0); CHECK_EQ(r.duration, -1.0);
		CHECK_EQ(recentProgress(nullptr, false).played, true);
	}
	CHECK_EQ(worthResuming(120, -1), true);		// unknown length
}

static void testBrowser()
{
	CHECK_EQ(parentFolder("/data/roms/videos/Show"), std::string("/data/roms/videos"));
	CHECK_EQ(parentFolder("/data/roms/videos/Show/"), std::string("/data/roms/videos"));
	CHECK_EQ(parentFolder("/data"), std::string("/"));
	CHECK_EQ(parentFolder("/"), std::string("/"));

	char dir[] = "/tmp/bp-browser-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string d = dir;
	mkdir((d + "/Season 10").c_str(), 0755);
	mkdir((d + "/Season 2").c_str(), 0755);
	mkdir((d + "/.dotted").c_str(), 0755);
	for (const char* n : {"b.mkv", "A.mp4", "a.srt", ".c.mkv"}) std::ofstream(d + "/" + n) << "x";
	bool ok = false;
	auto e = listFolder(d, ok);
	CHECK_EQ(ok, true);
	CHECK_EQ(e.size(), (size_t)5);	// two folders, then every file (the subtitles too); nothing hidden
	if (e.size() == 5)
	{
		CHECK_EQ(e[0].name, std::string("Season 2"));
		CHECK_EQ(e[0].dir, true);
		CHECK_EQ(e[1].name, std::string("Season 10"));
		CHECK_EQ(e[2].name, std::string("A.mp4"));
		CHECK_EQ(e[3].name, std::string("a.srt"));
		CHECK_EQ(e[4].path, d + "/b.mkv");
		CHECK_EQ(e[4].dir, false);
	}
	// a folder with a ".hidden" file: left out unless asked for
	std::ofstream(d + "/Season 2/.hidden") << "";
	std::ofstream(d + "/Season 2/x.mkv") << "x";
	CHECK_EQ(listFolder(d, ok).size(), (size_t)4);
	CHECK_EQ(listFolder(d, ok, true).size(), (size_t)5);
	CHECK_EQ(isHiddenFolder(d + "/Season 2"), true);
	CHECK_EQ(insideHiddenFolder(d + "/Season 2/x.mkv"), true);
	CHECK_EQ(insideHiddenFolder(d + "/A.mp4"), false);
	unlink((d + "/Season 2/.hidden").c_str());
	unlink((d + "/Season 2/x.mkv").c_str());
	listFolder(d + "/missing", ok);
	CHECK_EQ(ok, false);
	for (const char* n : {"b.mkv", "A.mp4", "a.srt", ".c.mkv"}) unlink((d + "/" + n).c_str());
	for (const char* n : {"Season 10", "Season 2", ".dotted"}) rmdir((d + "/" + n).c_str());
	rmdir(dir);
}

// Recent's songs keep the list they played from (a playlist by name, a Files folder, a rail list as it played), the
// history file round-trips it, an older reader keeps its path and time; a file gone or on a card taken out says why
static void testRecentContext()
{
	const std::string DOT = "\xC2\xB7 ";
	std::vector<std::string> album = {"/m/A/1.mp3", "/m/A/2.mp3", "/m/A/3.mp3"};
	// what the Session plays, read into a context
	RecentContext pl = recentContextOf("/m/A/2.mp3", album, 1, 2, "Road", "Road", false);
	CHECK_EQ((int)pl.kind, (int)RecentContext::PLAYLIST);
	CHECK_EQ(pl.name, std::string("Road"));
	CHECK_EQ(pl.list.empty(), true);	// (a playlist is read again by its name)
	RecentContext al = recentContextOf("/m/A/3.mp3", album, 2, 0, "Album " + DOT + "Blue", "", true);
	CHECK_EQ((int)al.kind, (int)RecentContext::ALBUM);
	CHECK_EQ(al.name, std::string("Blue"));
	CHECK_EQ(al.title(), "Album " + DOT + "Blue");
	CHECK_EQ(al.list == album, true);
	CHECK_EQ(al.index, 2);
	CHECK_EQ((int)recentContextOf("/m/A/1.mp3", album, 0, 0, "Artist " + DOT + "Joni", "", true).kind, (int)RecentContext::ARTIST);
	RecentContext mf = recentContextOf("/m/A/1.mp3", album, 0, 0, "Folder " + DOT + "A", "", true);
	CHECK_EQ((int)mf.kind, (int)RecentContext::MUSIC_FOLDER);
	CHECK_EQ(mf.name, std::string("/m/A"));
	CHECK_EQ((int)recentContextOf("/m/A/1.mp3", album, 0, 0, "Random", "", true).kind, (int)RecentContext::RANDOM);
	RecentContext fo = recentContextOf("/m/A/1.mp3", album, 0, 0, "", "", false);
	CHECK_EQ((int)fo.kind, (int)RecentContext::FOLDER);
	CHECK_EQ(fo.name, std::string("/m/A"));
	// a selection of several folders, a nameless page list, an index that isn't the song: none
	CHECK_EQ((int)recentContextOf("/m/A/1.mp3", {"/m/A/1.mp3", "/m/B/1.mp3"}, 0, 0, "Selection", "", false).kind, (int)RecentContext::NONE);
	CHECK_EQ((int)recentContextOf("/m/A/1.mp3", album, 0, 2, "Selection", "", false).kind, (int)RecentContext::NONE);
	CHECK_EQ((int)recentContextOf("/m/A/1.mp3", album, 1, 2, "Road", "Road", false).kind, (int)RecentContext::NONE);
	// a long Keep playing list: the songs around this one
	std::vector<std::string> longList;
	for (int i = 0; i < 1000; i++) longList.push_back("/m/r/" + std::to_string(i) + ".mp3");
	RecentContext lr = recentContextOf("/m/r/900.mp3", longList, 900, 0, "Random", "", true);
	CHECK_EQ(lr.list.size(), RecentContext::LIST_MAX);
	CHECK_EQ(lr.list[lr.index], std::string("/m/r/900.mp3"));

	// the round trip: kinds, names, lists written once, the song's place; a video has none
	PlayHistory h;
	h.add("/v/film.mkv", 100);
	h.add("/m/A/1.mp3", 200);
	h.add("/m/A/3.mp3", 300);
	h.add("/m/A/2.mp3", 400);
	CHECK_EQ(h.setContext("/m/A/1.mp3", recentContextOf("/m/A/1.mp3", album, 0, 0, "Album " + DOT + "Blue", "", true)), true);
	CHECK_EQ(h.setContext("/m/A/3.mp3", al), true);
	CHECK_EQ(h.setContext("/m/A/3.mp3", al), false);	// (unchanged: nothing to write)
	CHECK_EQ(h.setContext("/m/A/2.mp3", pl), true);
	CHECK_EQ(h.setContext("/m/none.mp3", pl), false);
	std::string text = h.serialize();
	size_t lists = 0;
	for (size_t at = text.find("#list\t"); at != std::string::npos; at = text.find("#list\t", at + 1)) lists++;
	CHECK_EQ(lists, (size_t)1);	// two songs of one album: its list once
	PlayHistory back;
	back.parse(text);
	CHECK_EQ(back.items() == h.items(), true);
	CHECK_EQ(back.timeOf("/m/A/2.mp3"), (time_t)400);
	CHECK_EQ(back.contextOf("/m/A/3.mp3") == al, true);
	CHECK_EQ(back.contextOf("/m/A/2.mp3") == pl, true);
	CHECK_EQ(back.contextOf("/m/A/1.mp3").index, 0);
	CHECK_EQ((int)back.contextOf("/v/film.mkv").kind, (int)RecentContext::NONE);
	// played again: none until the session says where from
	back.add("/m/A/3.mp3", 500);
	CHECK_EQ((int)back.contextOf("/m/A/3.mp3").kind, (int)RecentContext::NONE);
	// an older version's file (path, time) reads as before; an older reader of ours takes the path and the time's
	// digits (strtoll stops at the tab) and skips the lists as comments
	PlayHistory old;
	old.parse("/m/A/1.mp3\t200\n/v/film.mkv\n");
	CHECK_EQ(old.items().size(), (size_t)2);
	CHECK_EQ((int)old.contextOf("/m/A/1.mp3").kind, (int)RecentContext::NONE);
	CHECK_EQ((time_t)std::strtoll("300\talbum\tBlue\tx\t2", nullptr, 10), (time_t)300);
	// a list whose line is gone (an older version wrote the file since): the song keeps no context
	PlayHistory torn;
	torn.parse("/m/A/3.mp3\t300\talbum\tBlue\tdeadbeef\t2\n");
	CHECK_EQ((int)torn.contextOf("/m/A/3.mp3").kind, (int)RecentContext::NONE);
	// Keep playing grew the list: the songs played from its start share the longer one, at their places
	PlayHistory grow;
	std::vector<std::string> r1 = {"/m/x.mp3", "/m/y.mp3"}, r2 = {"/m/x.mp3", "/m/y.mp3", "/m/z.mp3"};
	grow.add("/m/x.mp3");
	grow.add("/m/z.mp3");
	grow.setContext("/m/x.mp3", recentContextOf("/m/x.mp3", r1, 0, 0, "Random", "", true));
	grow.setContext("/m/z.mp3", recentContextOf("/m/z.mp3", r2, 2, 0, "Random", "", true));
	CHECK_EQ(grow.contextOf("/m/x.mp3").list == r2, true);
	CHECK_EQ(grow.contextOf("/m/x.mp3").index, 0);
	// what Keep playing added: where it begins, kept with the list (grown from a shorter one too) and read back
	std::vector<std::string> r3 = {"/m/x.mp3", "/m/y.mp3", "/m/z.mp3", "/m/w.mp3"};
	RecentContext kp = recentContextOf("/m/w.mp3", r3, 3, 0, "Album " + DOT + "Blue", "", true, {"/m/z.mp3", "/m/w.mp3"});
	CHECK_EQ(kp.addedAt, 2);
	grow.add("/m/w.mp3");
	grow.setContext("/m/w.mp3", kp);
	CHECK_EQ(grow.contextOf("/m/x.mp3").addedAt, 2);
	PlayHistory growBack;
	growBack.parse(grow.serialize());
	CHECK_EQ(growBack.contextOf("/m/x.mp3") == grow.contextOf("/m/x.mp3"), true);
	CHECK_EQ(growBack.contextOf("/m/w.mp3").addedAt, 2);
	CHECK_EQ(growBack.contextOf("/m/w.mp3").list == r3, true);
	// a folder moved: the songs' folders and lists follow
	PlayHistory mv;
	mv.add("/m/A/1.mp3");
	mv.setContext("/m/A/1.mp3", fo);
	mv.moved("/m/A", "/m/B");
	CHECK_EQ(mv.contextOf("/m/B/1.mp3").name, std::string("/m/B"));

	// a file gone: why, the card's name when its card is out
	std::vector<RemovableCard> cards = {{"/run/sd2", "Card 2", false}};
	CHECK_EQ(recentMissing("/run/sd2/m/a.mp3", true, cards), std::string(""));
	CHECK_EQ(recentMissing("/run/sd2/m/a.mp3", false, cards), std::string("Card 2 is out"));
	CHECK_EQ(recentMissing("/run/sd20/a.mp3", false, cards), std::string("Not on this handheld any more"));
	CHECK_EQ(recentMissing("/data/m/a.mp3", false, cards), std::string("Not on this handheld any more"));
	cards[0].in = true;	// back in, and the file still gone: it was deleted
	CHECK_EQ(recentMissing("/run/sd2/m/a.mp3", false, cards), std::string("Not on this handheld any more"));
}

static void testHistory()
{
	PlayHistory h;
	h.add("/v/a.mkv");
	h.add("/v/b.mkv");
	h.add("/v/a.mkv");	// again: first, once
	CHECK_EQ(h.items().size(), (size_t)2);
	CHECK_EQ(h.items()[0], std::string("/v/a.mkv"));
	for (int i = 0; i < 110; i++) h.add("/v/" + std::to_string(i));
	CHECK_EQ(h.items().size(), PlayHistory::MAX);	// 100 at most: the oldest go
	CHECK_EQ(h.items()[0], std::string("/v/109"));
	CHECK_EQ(h.items().back(), std::string("/v/10"));

	{
		// the network's taken out, the card's kept in their order
		PlayHistory m;
		m.add("/card/a.mkv");
		m.add("bpnet://ab12cd34/Media/b.mkv");
		m.add("/card/c.mkv");
		m.removeIf([](const std::string& p) { return isNetPath(p); });
		CHECK_EQ(m.items().size(), (size_t)2);
		CHECK_EQ(m.items()[0], std::string("/card/c.mkv"));
		CHECK_EQ(m.items()[1], std::string("/card/a.mkv"));
	}
	PlayHistory back;
	back.parse(h.serialize() + "/v/39\n");	// a repeat in the file is read once
	CHECK_EQ(back.items() == h.items(), true);
	// when each played (All recent's groups): a file an older version wrote has the path alone (no time)
	struct tm tmv{};
	tmv.tm_year = 2026 - 1900;
	tmv.tm_mon = 10;
	tmv.tm_mday = 20;
	tmv.tm_hour = 12;
	time_t now = mktime(&tmv);
	PlayHistory timed;
	timed.add("/v/today.mkv", now - 3600);
	timed.add("/v/yesterday.mkv", now - 86400);
	timed.add("/v/earlier.mkv", now - 5 * 86400);
	timed.add("/v/old.mkv");
	CHECK_EQ(timed.timeOf("/v/today.mkv"), now - 3600);
	CHECK_EQ(timed.timeOf("/v/old.mkv"), PlayHistory::NO_TIME);
	CHECK_EQ(timed.timeOf("/v/none.mkv"), PlayHistory::NO_TIME);
	CHECK_EQ(PlayHistory::dayGroup(now - 3600, now), (int)PlayHistory::TODAY);
	CHECK_EQ(PlayHistory::dayGroup(now - 86400, now), (int)PlayHistory::YESTERDAY);
	CHECK_EQ(PlayHistory::dayGroup(now - 5 * 86400, now), (int)PlayHistory::EARLIER);
	CHECK_EQ(PlayHistory::dayGroup(PlayHistory::NO_TIME, now), (int)PlayHistory::EARLIER);
	CHECK_EQ(std::string(PlayHistory::dayName(PlayHistory::TODAY)), std::string("Today"));
	PlayHistory reread;
	reread.parse(timed.serialize() + "/v/oldline.mkv\n");
	CHECK_EQ(reread.timeOf("/v/today.mkv"), now - 3600);
	CHECK_EQ(reread.timeOf("/v/oldline.mkv"), PlayHistory::NO_TIME);
	CHECK_EQ(reread.items().size(), (size_t)5);
	CHECK_EQ(reread.items()[2], std::string("/v/yesterday.mkv"));
	// Remove from Recent: that one, the rest in their order
	CHECK_EQ(back.remove("/v/108"), true);
	CHECK_EQ(back.remove("/v/108"), false);
	CHECK_EQ(back.items().size(), PlayHistory::MAX - 1);
	CHECK_EQ(back.items()[0], std::string("/v/109"));
	CHECK_EQ(back.items()[1], std::string("/v/107"));
	back.clear();
	CHECK_EQ(back.items().empty(), true);
}

// the sleep timer's pure rule (sleeptimer.h): the count, its last minute and fade, the snooze, the end of a song, the
// list ending first, the dark before the sleep
// main's loop wakes for each of the timer's moments, however idle (the handheld's loop waits on events: the dark's
// grace once went by unseen)
// Japanese text is told by its kana (its kanji then take Fusion Pixel's Japanese forms on the panels)
static void testHasKana()
{
	CHECK(hasKana("ウルトラマンガイア／ED2"));
	CHECK(hasKana("ひらがな"));
	CHECK(hasKana("\xef\xbd\xb1"));	// half-width katakana A
	CHECK(!hasKana("菊田 知彦"));	// kanji alone: not told
	CHECK(!hasKana("特撮・闇"));	// the middle dot alone: Chinese uses it too
	CHECK(!hasKana("Plain ASCII, «Latin-1» — and “quotes”"));
}

static void testSleepNextMs()
{
	const uint64_t MIN = 60000;
	SleepTimer t;
	CHECK_EQ(sleepNextMs(t, 0), (int64_t)-1);	// off: nothing ahead
	sleepSet(t, 30, 30 * MIN, 1000);
	CHECK_EQ(sleepNextMs(t, 1000), (int64_t)(29 * MIN));	// to the last minute
	SleepIn in;
	in.now = 1000 + 29 * MIN + 500;
	in.loaded = true;
	sleepTick(t, in);
	CHECK_EQ(sleepNextMs(t, in.now), (int64_t)(MIN - 500));	// in it: to the end
	in.now = 1000 + 30 * MIN;
	CHECK_EQ(sleepTick(t, in).pause, true);
	CHECK_EQ(sleepNextMs(t, in.now), (int64_t)SLEEP_DARK_MS);	// dark: to the sleep
	CHECK_EQ(sleepNextMs(t, in.now + SLEEP_DARK_MS + 5), (int64_t)0);	// late: at once
	CHECK(SLEEP_DARK_MS <= 5000);	// a short grace, not a wait
	sleepSetItemEnd(t);
	CHECK_EQ(sleepNextMs(t, 0), (int64_t)-1);	// End of this song follows what plays
}

static void testSleepTimer()
{
	const uint64_t MIN = 60000;
	auto at = [](uint64_t now, bool loaded = true, double left = -1, bool ended = false) {
		SleepIn in;
		in.now = now;
		in.loaded = loaded;
		in.itemLeft = left;
		in.itemEnded = ended;
		return in;
	};
	SleepTimer t;
	// off: inert, says nothing
	CHECK_EQ(sleepTick(t, at(0)).pause, false);
	CHECK_EQ(sleepLabel(t, at(0), "Song"), std::string(""));
	// 30 min from 1000: minutes rounded up, the phase Running, no fade
	sleepSet(t, 30, 30 * MIN, 1000);
	CHECK_EQ(sleepLabel(t, at(1000), "Song"), std::string("30 min"));
	CHECK_EQ(sleepLabel(t, at(1000 + 6 * MIN + 1), "Song"), std::string("24 min"));
	SleepOut o = sleepTick(t, at(1000 + 10 * MIN));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	CHECK_EQ(o.fade, 1.0);
	// its last minute: Warning, the label in seconds, the fade linear to 0
	o = sleepTick(t, at(1000 + 29 * MIN));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Warning);
	CHECK_EQ(o.fade, 1.0);
	CHECK_EQ(sleepLabel(t, at(1000 + 29 * MIN), "Song"), std::string("1:00"));
	o = sleepTick(t, at(1000 + 29 * MIN + 30000));
	CHECK_EQ(o.fade, 0.5);
	CHECK_EQ(sleepLabel(t, at(1000 + 29 * MIN + 12000), "Song"), std::string("0:48"));
	CHECK_EQ(sleepLabel(t, at(1000 + 30 * MIN - 1), "Song"), std::string("0:01"));
	// 0:00: pause, dark, fade at 0; then the grace's few seconds later the sleep, and the timer is off
	o = sleepTick(t, at(1000 + 30 * MIN));
	CHECK_EQ(o.pause, true);
	CHECK_EQ(o.fade, 0.0);
	CHECK_EQ((int)t.phase, (int)SleepPhase::Dark);
	CHECK_EQ(sleepRunning(t), false);
	CHECK_EQ(sleepTick(t, at(1000 + 30 * MIN + SLEEP_DARK_MS - 1)).sleep, false);
	o = sleepTick(t, at(1000 + 30 * MIN + SLEEP_DARK_MS));
	CHECK_EQ(o.sleep, true);
	CHECK_EQ((int)t.phase, (int)SleepPhase::Off);
	CHECK_EQ(sleepTick(t, at(1000 + 40 * MIN)).sleep, false);	// once
	// snooze in the last minute: 10 more on what was left, back to Running, the fade over
	sleepSet(t, 15, 15 * MIN, 0);
	sleepTick(t, at(15 * MIN - 48000));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Warning);
	sleepSnooze(t, 10 * MIN, at(15 * MIN - 48000));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	CHECK_EQ(t.deadline, 25 * MIN);
	CHECK_EQ(sleepTick(t, at(15 * MIN)).fade, 1.0);
	// a snooze while it is off or dark does nothing
	SleepTimer off;
	sleepSnooze(off, 10 * MIN, at(0));
	CHECK_EQ((int)off.phase, (int)SleepPhase::Off);
	// a new choice replaces a running one, from now; minutes 0 is off
	sleepSet(t, 45, 45 * MIN, 5 * MIN);
	CHECK_EQ(t.deadline, 50 * MIN);
	CHECK_EQ(t.minutes, 45);
	sleepSet(t, 0, 0, 5 * MIN);
	CHECK_EQ((int)t.phase, (int)SleepPhase::Off);
	// End of this song: the item's word, its last 60 s the card (no fade), its end the pause
	sleepSetItemEnd(t);
	CHECK_EQ(sleepLabel(t, at(0, true, 200), "Song"), std::string("Song"));
	CHECK_EQ(sleepLabel(t, at(0, true, -1), "Song"), std::string("Song"));
	o = sleepTick(t, at(0, true, 200));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	o = sleepTick(t, at(1000, true, 48));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Warning);
	CHECK_EQ(o.fade, 1.0);
	CHECK_EQ(sleepLabel(t, at(1000, true, 48), "Song"), std::string("0:48"));
	// a skip to a longer song: back to Running; its end is what counts
	sleepTick(t, at(2000, true, 180));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	o = sleepTick(t, at(3000, true, 0, true));
	CHECK_EQ(o.pause, true);
	CHECK_EQ((int)t.phase, (int)SleepPhase::Dark);
	// End of this song snoozed: a length from the song's end
	sleepSetItemEnd(t);
	sleepTick(t, at(0, true, 30));
	sleepSnooze(t, 10 * MIN, at(0, true, 30));
	CHECK_EQ((int)t.kind, (int)SleepKind::Minutes);
	CHECK_EQ(t.deadline, 30000 + 10 * MIN);
	// End of this song and the list's end: it ends then
	sleepSetItemEnd(t);
	sleepTick(t, at(0, true, 100));
	CHECK_EQ(sleepTick(t, at(500, false)).pause, true);
	// the list ends first (24 min left): its last minute starts now, nothing to fade; a snooze runs 10 more and
	// doesn't jump back; then pause (nothing to fade) and dark
	sleepSet(t, 30, 30 * MIN, 0);
	sleepTick(t, at(6 * MIN));
	o = sleepTick(t, at(6 * MIN + 1000, false));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Warning);
	CHECK_EQ(t.listEnded, true);
	CHECK_EQ(o.fade, 1.0);
	CHECK_EQ(sleepLabel(t, at(6 * MIN + 1000, false), "Song"), std::string("1:00"));
	sleepSnooze(t, 10 * MIN, at(6 * MIN + 2000, false));
	sleepTick(t, at(6 * MIN + 3000, false));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	CHECK_EQ(t.deadline, 6 * MIN + 1000 + SLEEP_WARN_MS + 10 * MIN);
	o = sleepTick(t, at(t.deadline, false));
	CHECK_EQ(o.pause, true);
	CHECK_EQ(o.fade, 1.0);
	// set with nothing loaded: no list to end, it counts on
	sleepSet(t, 15, 15 * MIN, 0);
	sleepTick(t, at(1000, false));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Running);
	CHECK_EQ(t.listEnded, false);
	// a length shorter than its last minute (a test's few seconds): the warning at once
	sleepSet(t, 30, 3000, 0);
	sleepTick(t, at(0));
	CHECK_EQ((int)t.phase, (int)SleepPhase::Warning);
	CHECK_EQ(sleepLeftMs(t, at(1000)), 2000);
}

// the sleep timer's sheet and warning (kitlayout.h): 282 tall, the seven tiles inside and apart, the cursor's moves;
// the warning's card 40 above the foot with its keys inside
static void testSleepLayout()
{
	lay::SleepSheet s = lay::sleepSheet();
	CHECK_EQ(s.sheet.box.h, 282);
	auto inside = [](lay::Box in, lay::Box b) { return b.x >= in.x && b.y >= in.y && b.x + b.w <= in.x + in.w && b.y + b.h <= in.y + in.h; };
	auto apart = [](lay::Box a, lay::Box b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; };
	for (int i = 0; i < lay::SLEEP_TILES; i++)
	{
		CHECK(inside(s.sheet.box, s.tile[i]));
		CHECK(s.tile[i].h >= 44);
		CHECK(s.tile[i].y > s.label.y);
		CHECK(s.tile[i].y + s.tile[i].h <= s.foot.y);
		for (int j = i + 1; j < lay::SLEEP_TILES; j++) CHECK(apart(s.tile[i], s.tile[j]));
	}
	// both rows end on the margin
	CHECK_EQ(s.tile[4].x + s.tile[4].w, lay::PANEL_W - lay::SHEET_PAD);
	CHECK_EQ(s.tile[6].x + s.tile[6].w, lay::PANEL_W - lay::SHEET_PAD);
	CHECK(s.foot.y + s.foot.h <= s.sheet.hints.y);
	CHECK_EQ(lay::sleepMove(0, lay::Dir::Down), 5);
	CHECK_EQ(lay::sleepMove(3, lay::Dir::Down), 6);
	CHECK_EQ(lay::sleepMove(5, lay::Dir::Up), 1);
	CHECK_EQ(lay::sleepMove(6, lay::Dir::Up), 4);
	CHECK_EQ(lay::sleepMove(5, lay::Dir::Right), 6);
	CHECK_EQ(lay::sleepMove(6, lay::Dir::Right), 6);
	CHECK_EQ(lay::sleepMove(0, lay::Dir::Left), 0);
	CHECK_EQ(lay::sleepMove(4, lay::Dir::Right), 4);
	lay::SleepWarn w = lay::sleepWarn();
	CHECK_EQ(w.card.y + w.card.h, lay::PANEL_H - lay::WARN_FOOT);
	CHECK_EQ(w.card.h, lay::SLEEP_WARN_H);
	CHECK(inside(w.card, w.snooze));
	CHECK(inside(w.card, w.off));
	CHECK(inside(w.card, w.line));
	CHECK(apart(w.snooze, w.off));
	CHECK(apart(w.line, w.snooze));
}

static void testIdleSleep()
{
	IdleHolds none;
	// not yet: under the setting's minutes
	CHECK_EQ((int)idleDecide(599, 10, none).verdict, (int)IdleVerdict::NotYet);
	// due and nothing holds: sleep
	CHECK_EQ((int)idleDecide(600, 10, none).verdict, (int)IdleVerdict::Sleep);
	// 0: never; negative the same
	CHECK_EQ((int)idleDecide(99999, 0, none).verdict, (int)IdleVerdict::Off);
	CHECK_EQ((int)idleDecide(99999, -1, none).verdict, (int)IdleVerdict::Off);
	// each hold blocks it, and says why
	bool IdleHolds::* all[] = {&IdleHolds::playing, &IdleHolds::browserOut, &IdleHolds::fileJob, &IdleHolds::mangaDownloads,
		&IdleHolds::mangaEngine, &IdleHolds::webActive, &IdleHolds::updating, &IdleHolds::charging};
	for (auto m : all)
	{
		IdleHolds h;
		h.*m = true;
		IdleDecision d = idleDecide(601, 10, h);
		CHECK_EQ((int)d.verdict, (int)IdleVerdict::Held);
		CHECK_EQ(d.why.empty(), false);
		// a hold before the time: just not yet
		CHECK_EQ((int)idleDecide(10, 10, h).verdict, (int)IdleVerdict::NotYet);
	}
	// fractions of a minute
	CHECK_EQ((int)idleDecide(30, 0.5, none).verdict, (int)IdleVerdict::Sleep);
	// the conf: the last line wins, comments and spaces are fine, a missing key isn't found
	bool f = true;
	CHECK_EQ(parseAutosleepMinutes("# x\nlid_sleep = yes\n", f), 0.0);
	CHECK_EQ(f, false);
	CHECK_EQ(parseAutosleepMinutes("autosleep_minutes = 10\n  autosleep_minutes=3.5 \r\n", f), 3.5);
	CHECK_EQ(f, true);
	CHECK_EQ(parseAutosleepMinutes("autosleep_minutes = 0\n", f), 0.0);
	CHECK_EQ(f, true);
	CHECK_EQ(parseAutosleepMinutes("# autosleep_minutes = 5\n", f), 0.0);
	CHECK_EQ(f, false);
}

// Lid or sleep in incognito: only a real open -> closed transition with incognito on at that moment is a trigger
static void testIncognitoLid()
{
	// not a lid close (a wake, a duplicate, a follow-up after the lid reopened): nothing at all, whatever the rest says
	CHECK_EQ((int)incognitoLidAction(false, true, LID_INCOGNITO_CLOSE_ALL), (int)IncognitoLidAction::NotInCharge);
	CHECK_EQ((int)incognitoLidAction(false, true, LID_INCOGNITO_QUIT), (int)IncognitoLidAction::NotInCharge);
	// incognito off: the setting is not consulted, nothing closes
	CHECK_EQ((int)incognitoLidAction(true, false, LID_INCOGNITO_CLOSE_ALL), (int)IncognitoLidAction::NotInCharge);
	CHECK_EQ((int)incognitoLidAction(true, false, LID_INCOGNITO_QUIT), (int)IncognitoLidAction::NotInCharge);
	// on, and the row's three choices
	CHECK_EQ((int)incognitoLidAction(true, true, LID_INCOGNITO_NOTHING), (int)IncognitoLidAction::NotInCharge);
	CHECK_EQ((int)incognitoLidAction(true, true, LID_INCOGNITO_CLOSE_ALL), (int)IncognitoLidAction::CloseAll);
	CHECK_EQ((int)incognitoLidAction(true, true, LID_INCOGNITO_QUIT), (int)IncognitoLidAction::Quit);
	// a value from nowhere is not a trigger
	CHECK_EQ((int)incognitoLidAction(true, true, 99), (int)IncognitoLidAction::NotInCharge);
}

// When the lid closes: Keep playing. bananad's reading of the conf, the rewrite and its undo (lidsleep.h)
static void testLidSleepConf()
{
	bool f = true;
	// bananad's rules: '#' first is a comment, trimmed key and value, yes/1 true, anything else false, last wins
	CHECK_EQ(lidSleepIn("# lid_sleep = no\n", f), false);
	CHECK_EQ(f, false);
	CHECK_EQ(lidSleepIn("  lid_sleep\t=  yes \r\n", f), true);
	CHECK_EQ(f, true);
	CHECK_EQ(lidSleepIn("lid_sleep = 1\nlid_sleep = off\n", f), false);
	CHECK_EQ(lidSleepIn("lid_sleep = no\nlid_sleep=1", f), true);
	CHECK_EQ(lidSleepIn("lid_sleeps = no\n", f), false);
	CHECK_EQ(f, false);
	// on by default; /data over /etc
	CHECK_EQ(lidSleepEffective("", ""), true);
	CHECK_EQ(lidSleepEffective("lid_sleep = no\n", ""), false);
	CHECK_EQ(lidSleepEffective("lid_sleep = no\n", "lid_sleep = yes\n"), true);
	CHECK_EQ(lidSleepEffective("lid_sleep = yes\n", "volume_step = 5\n"), true);

	// changed: only the last lid_sleep line, every other byte kept; the undo gives back the file exactly
	const std::string conf = "# BananaOS\nvolume_step = 5\nlid_sleep = yes\nautosleep_minutes = 10\nlid_sleep=yes  \nled_brightness = 0";
	LidNote n;
	std::string off = lidSleepOff(conf, true, n);
	CHECK_EQ(n.mode, std::string("changed"));
	CHECK_EQ(n.was, std::string("lid_sleep=yes  "));
	CHECK_EQ(off, std::string("# BananaOS\nvolume_step = 5\nlid_sleep = yes\nautosleep_minutes = 10\nlid_sleep = no\nled_brightness = 0"));
	CHECK_EQ(lidSleepEffective("", off), false);
	n.conf = "/data/banana/bananad.conf";
	LidNote back;
	CHECK_EQ(parseLidNote(lidNoteText(n), back), true);
	CHECK_EQ(back.was, n.was);
	CHECK_EQ(back.conf, n.conf);
	std::string out;
	CHECK_EQ((int)lidRestore(off, true, back, out), (int)LidRestore::Write);
	CHECK_EQ(out, conf);
	// another setting changed meanwhile (BananaOS's Settings): kept, the line still put back
	std::string other = off + "\ndim_minutes = 3\n";
	CHECK_EQ((int)lidRestore(other, true, back, out), (int)LidRestore::Write);
	CHECK_EQ(out, conf + "\ndim_minutes = 3\n");
	// the user's own choice since (Closing the lid set again): theirs wins, nothing written
	std::string theirs = off;
	theirs.replace(theirs.find("lid_sleep = no"), 14, "lid_sleep = yes");
	CHECK_EQ((int)lidRestore(theirs, true, back, out), (int)LidRestore::Skip);
	CHECK_EQ((int)lidRestore(off + "\nlid_sleep = no ", true, back, out), (int)LidRestore::Skip);	// not our bytes
	CHECK_EQ((int)lidRestore("", false, back, out), (int)LidRestore::Skip);	// the file gone

	// added: no line in /data (the default, or /etc's yes): one appended, and taken out again
	const std::string noLine = "volume_step = 5\n";
	off = lidSleepOff(noLine, true, n);
	CHECK_EQ(n.mode, std::string("added"));
	CHECK_EQ(off, noLine + "lid_sleep = no\n");
	CHECK_EQ((int)lidRestore(off, true, n, out), (int)LidRestore::Write);
	CHECK_EQ(out, noLine);
	// ... a file without its last newline gets one before the line, and loses it again
	off = lidSleepOff("volume_step = 5", true, n);
	CHECK_EQ(n.nl, true);
	CHECK_EQ(off, std::string("volume_step = 5\nlid_sleep = no\n"));
	CHECK_EQ((int)lidRestore(off, true, n, out), (int)LidRestore::Write);
	CHECK_EQ(out, std::string("volume_step = 5"));
	// created: no file at all; removed after, unless something else went in it meanwhile
	off = lidSleepOff("", false, n);
	CHECK_EQ(n.mode, std::string("created"));
	CHECK_EQ(off, std::string("lid_sleep = no\n"));
	CHECK_EQ((int)lidRestore(off, true, n, out), (int)LidRestore::Remove);
	CHECK_EQ((int)lidRestore(off + "dim_minutes = 3\n", true, n, out), (int)LidRestore::Write);
	CHECK_EQ(out, std::string("dim_minutes = 3\n"));
	// a note that isn't one
	CHECK_EQ(parseLidNote("mode=what\nwrote=x\nconf=/c\n", back), false);
	CHECK_EQ(parseLidNote("", back), false);

	// the USB sound cards in /proc/asound/cards
	std::vector<int> usb = usbSoundCards(
		" 0 [rockchiprk817 ]: rockchip_rk817 - rockchip,rk817-codec\n"
		"                      rockchip,rk817-codec\n"
		" 1 [Device        ]: USB-Audio - USB Audio Device\n"
		"                      GeneralPlus USB Audio Device at usb-xhci-hcd.0.auto-1, full speed\n");
	CHECK_EQ(usb.size(), (size_t)1);
	CHECK_EQ(usb.empty() ? -1 : usb[0], 1);
	CHECK_EQ(usbSoundCards("--- no soundcards ---\n").empty(), true);
}

static void testBattery()
{
	char dir[] = "/tmp/bp-power-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string d = dir;
	CHECK_EQ(readBattery(d + "/none").percent, -1);	// no supplies: no battery
	mkdir((d + "/battery").c_str(), 0755);
	mkdir((d + "/usb").c_str(), 0755);
	std::ofstream(d + "/battery/type") << "Battery\n";
	std::ofstream(d + "/battery/capacity") << "57\n";
	std::ofstream(d + "/battery/status") << "Discharging\n";
	std::ofstream(d + "/usb/type") << "USB\n";
	std::ofstream(d + "/usb/online") << "0\n";
	BatteryState b = readBattery(d);
	CHECK_EQ(b.percent, 57);
	CHECK_EQ(b.charging, false);
	// the rk817's gauge says Discharging on the cable: the charger online says charging
	std::ofstream(d + "/usb/online") << "1\n";
	CHECK_EQ(readBattery(d).charging, true);
	std::ofstream(d + "/usb/online") << "0\n";
	std::ofstream(d + "/battery/status") << "Full\n";
	CHECK_EQ(readBattery(d).charging, true);
	CHECK_EQ(parseSettings("").batteryPercent, false);	// the percent: off by default
	CHECK_EQ(parseSettings("").keepPhotoZoom, true);
	CHECK_EQ(parseSettings("").panRight, false);	// the pan area: left by default
	Settings ph;
	ph.keepPhotoZoom = false;
	ph.panRight = true;
	Settings phb = parseSettings(serializeSettings(ph));
	CHECK_EQ(phb.keepPhotoZoom, false);
	CHECK_EQ(phb.panRight, true);
	CHECK_EQ(parseSettings("").checkUpdates, true);
	CHECK_EQ(parseSettings("check-updates = no\n").checkUpdates, false);
	Settings later;
	later.updateRemindAfter = 1794100000;
	CHECK_EQ(parseSettings(serializeSettings(later)).updateRemindAfter, 1794100000LL);
	CHECK_EQ(parseSettings("").dragBox, true);	// a drag moves the box over the small photo
	CHECK_EQ(parseSettings("pan-drag = photo\n").dragBox, false);
	ph.dragBox = false;
	CHECK_EQ(parseSettings(serializeSettings(ph)).dragBox, false);
	for (const char* f : {"/battery/type", "/battery/capacity", "/battery/status", "/usb/type", "/usb/online"}) unlink((d + f).c_str());
	rmdir((d + "/battery").c_str());
	rmdir((d + "/usb").c_str());
	rmdir(dir);
}

static void testPlaylist()
{
	CHECK_EQ(isVideoFile("a.MKV"), true);
	CHECK_EQ(isVideoFile("a.srt"), false);
	CHECK_EQ(isVideoFile(".hidden.mp4"), false);
	for (const char* a : {"a.mp3", "b.FLAC", "c.ogg", "d.wav", "e.m4a", "f.opus", "g.m4b"})
	{
		CHECK_EQ(isAudioFile(a), true);
		CHECK_EQ(isMediaFile(a), true);
	}
	CHECK_EQ(isAudioFile("a.mkv"), false);
	CHECK_EQ(isAviFile("My Film.AVI"), true);
	CHECK_EQ(isAviFile("bpnet://3a3cff8c/Media/a.divx"), true);
	CHECK_EQ(isAviFile("a.mkv"), false);
	CHECK_EQ(isMediaFile("a.txt"), false);
	// back from the player: the row that played (a file listed twice: the hint's row), else its first, else none
	{
		std::vector<std::string> rows = {"/a.mp3", "/b.mp3", "/a.mp3"};
		CHECK_EQ(playingRow(rows, 2, "/a.mp3"), 2);
		CHECK_EQ(playingRow(rows, 1, "/a.mp3"), 0);
		CHECK_EQ(playingRow(rows, 9, "/b.mp3"), 1);
		CHECK_EQ(playingRow(rows, -1, "/c.mp3"), -1);
		CHECK_EQ(playingRow(rows, 0, ""), -1);
	}
	CHECK_EQ(naturalLess("ep2.mkv", "ep10.mkv"), true);
	CHECK_EQ(naturalLess("ep10.mkv", "ep2.mkv"), false);
	CHECK_EQ(naturalLess("Ep 02.mkv", "ep 3.mkv"), true);
	CHECK_EQ(naturalLess("a.mkv", "B.mkv"), true);

	char dir[] = "/tmp/bp-playlist-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string d = dir;
	for (const char* n : {"ep10.mkv", "ep2.mkv", "ep1.mp4", "ep2.srt", "notes.txt"}) std::ofstream(d + "/" + n) << "x";
	int index = -1;
	auto list = siblingVideos(d + "/ep2.mkv", index);
	CHECK_EQ(list.size(), (size_t)3);
	CHECK_EQ(index, 1);
	if (list.size() == 3)
	{
		CHECK_EQ(list[0], d + "/ep1.mp4");
		CHECK_EQ(list[2], d + "/ep10.mkv");
	}
	auto alone = siblingVideos(d + "/missing.mkv", index);
	CHECK_EQ(alone.size(), (size_t)1);
	CHECK_EQ(index, 0);
	for (const char* n : {"ep10.mkv", "ep2.mkv", "ep1.mp4", "ep2.srt", "notes.txt"}) unlink((d + "/" + n).c_str());

	// photos step through photos, videos and songs through videos and songs
	for (const char* n : {"a.jpg", "b.mkv", "c.PNG", "d.mp3"}) std::ofstream(d + "/" + n) << "x";
	auto photos = siblingVideos(d + "/c.PNG", index);
	CHECK_EQ(photos.size(), (size_t)2);
	CHECK_EQ(index, 1);
	auto media = siblingVideos(d + "/d.mp3", index);
	CHECK_EQ(media.size(), (size_t)2);
	CHECK_EQ(index, 1);
	if (media.size() == 2) CHECK_EQ(media[0], d + "/b.mkv");
	CHECK_EQ(folderHasCover(d + "/d.mp3"), false);	// a.jpg is no cover's name
	std::ofstream(d + "/Folder.JPG") << "x";
	CHECK_EQ(folderHasCover(d + "/d.mp3"), true);
	unlink((d + "/Folder.JPG").c_str());
	for (const char* n : {"a.jpg", "b.mkv", "c.PNG", "d.mp3"}) unlink((d + "/" + n).c_str());
	rmdir(dir);
}

static void testPhoto()
{
	CHECK_EQ(isPhotoFile("IMG_0001.JPG"), true);
	CHECK_EQ(isPhotoFile("a.webp"), true);
	CHECK_EQ(yearFromDate("2021-05-03"), "2021");
	CHECK_EQ(yearFromDate("20210503"), "2021");
	CHECK_EQ(yearFromDate("May 1999"), "1999");
	CHECK_EQ(yearFromDate("12"), "");
	CHECK_EQ(yearFromDate("0000"), "");
	CHECK_EQ(trackText(" 3/12 "), "3/12");
	CHECK_EQ(trackText("x"), "");
	CHECK_EQ(isPhotoFile("a.mkv"), false);
	CHECK_EQ(isMediaFile("cover.jpg"), true);

	CHECK_EQ(stepZoom(1, 1), 1.5);
	CHECK_EQ(stepZoom(1.5, 1), 2.0);
	CHECK_EQ(stepZoom(8, 1), 8.0);
	CHECK_EQ(stepZoom(1, -1), 1.0);
	CHECK_EQ(stepZoom(2.5, -1), 2.0);	// from between steps: the one below
	CHECK_EQ(stepZoom(2.5, 1), 3.0);

	// a 4:3 photo on the 4:3 panel fits exactly; 2x: twice the panel, half a panel each way to move
	PhotoScale s = photoScale(4.0 / 3, 4.0 / 3, false, 1);
	CHECK_EQ(s.x, 1.0);
	CHECK_EQ(s.y, 1.0);
	CHECK_EQ(maxPan(1), 0.0);
	CHECK_EQ(maxPan(2), 0.25);
	// a 2:3 portrait fits by its height: half the panel's width
	s = photoScale(2.0 / 3, 4.0 / 3, false, 1);
	CHECK_EQ(s.x, 0.5);
	CHECK_EQ(s.y, 1.0);
	// filled: as wide as the panel, twice as tall
	s = photoScale(2.0 / 3, 4.0 / 3, true, 1);
	CHECK_EQ(s.x, 1.0);
	CHECK_EQ(s.y, 2.0);

	// an EXIF block: little-endian, IFD0 with Make and Orientation 6, an Exif IFD with DateTimeOriginal
	auto le16 = [](std::string& b, unsigned v) { b += (char)(v & 0xFF); b += (char)(v >> 8); };
	auto le32 = [&](std::string& b, unsigned v) { le16(b, v & 0xFFFF); le16(b, v >> 16); };
	std::string tiff = "II";
	le16(tiff, 42);
	le32(tiff, 8);
	// IFD0 at 8: 3 entries (12 bytes each), next-IFD 0 -> ends at 8 + 2 + 36 + 4 = 50
	le16(tiff, 3);
	le16(tiff, 0x010F); le16(tiff, 2); le32(tiff, 6); le32(tiff, 50);	// Make "Canon\0" at 50
	le16(tiff, 0x0112); le16(tiff, 3); le32(tiff, 1); le32(tiff, 6);
	le16(tiff, 0x8769); le16(tiff, 4); le32(tiff, 1); le32(tiff, 56);	// Exif IFD at 56
	le32(tiff, 0);
	tiff += std::string("Canon\0", 6);
	le16(tiff, 1);	// at 56: one entry, its text at 56 + 2 + 12 + 4 = 74
	le16(tiff, 0x9003); le16(tiff, 2); le32(tiff, 20); le32(tiff, 74);
	le32(tiff, 0);
	tiff += std::string("2024:05:01 13:45:10\0", 20);
	std::string app1 = std::string("Exif\0\0", 6) + tiff;
	std::string jpeg = "\xFF\xD8\xFF\xE1";
	jpeg += (char)((app1.size() + 2) >> 8);
	jpeg += (char)((app1.size() + 2) & 0xFF);
	jpeg += app1 + "\xFF\xDA";
	ExifInfo e = parseExif(jpeg);
	CHECK_EQ(e.orientation, 6);
	CHECK_EQ(e.make, std::string("Canon"));
	CHECK_EQ(e.taken, std::string("2024:05:01 13:45:10"));
	CHECK_EQ(exifRotation(e.orientation), 90);
	CHECK_EQ(exifDate(e.taken), std::string("2024-05-01 13:45"));
	CHECK_EQ(parseExif("not a jpeg").orientation, 1);
	// padded with 0xFF before the marker: still found
	std::string padded = "\xFF\xD8\xFF" + jpeg.substr(2);
	CHECK_EQ(parseExif(padded).orientation, 6);
	// an IFD offset out of the block: nothing read from the header's bytes
	std::string badOff = jpeg;
	badOff[2 + 2 + 2 + 6 + 4] = (char)0xF0;	// IFD0's offset (in the TIFF header, after "II" 42)
	CHECK_EQ(parseExif(badOff).make, std::string());
	CHECK_EQ(exifDate("garbage that is long"), std::string());
	CHECK_EQ(lavfiSafePath("/data/home/.config/banana-player"), true);
	CHECK_EQ(lavfiSafePath("/a/co:lon"), false);
	CHECK_EQ(lavfiSafePath("/a/eq=x"), false);
	CHECK_EQ(exifRotation(8), 270);
}

static void testUpdate()
{
	CHECK_EQ(compareVersions("0.2.10", "0.2.9") > 0, true);
	CHECK_EQ(compareVersions("v0.2.2", "0.2.2"), 0);
	CHECK_EQ(compareVersions("0.2", "0.2.1") < 0, true);
	CHECK_EQ(compareVersions("1.0.0", "0.9.9") > 0, true);
	CHECK_EQ(sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	// two blocks (56 bytes: the padding spills over)
	CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
		std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
	CHECK_EQ(parseSha256File("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  x.zip\n"),
		std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	CHECK_EQ(parseSha256File("not a digest"), std::string());

	// GitHub's answer, in its order: the zip's name, size, then its URL (an uploader's object between, no size)
	std::string json = "{\"tag_name\": \"v0.3.0\", \"name\": \"Banana Player 0.3.0\", \"assets\": ["
		"{\"name\": \"BananaPlayer-0.3.0-aarch64.zip\", \"uploader\": {\"login\": \"x\"}, \"size\": 14344040, "
		"\"browser_download_url\": \"https:\\/\\/github.com\\/a\\/BananaPlayer-0.3.0-aarch64.zip\"},"
		"{\"name\": \"BananaPlayer-0.3.0-aarch64.zip.sha256\", \"size\": 97, "
		"\"browser_download_url\": \"https://github.com/a/BananaPlayer-0.3.0-aarch64.zip.sha256\"}]}";
	Release r;
	CHECK_EQ(parseRelease(json, r), true);
	CHECK_EQ(r.version, std::string("0.3.0"));
	CHECK_EQ(r.zipUrl, std::string("https://github.com/a/BananaPlayer-0.3.0-aarch64.zip"));
	CHECK_EQ(r.shaUrl, std::string("https://github.com/a/BananaPlayer-0.3.0-aarch64.zip.sha256"));
	CHECK_EQ(r.zipSize, (int64_t)14344040);
	CHECK_EQ(parseRelease("{\"message\": \"API rate limit exceeded\"}", r), false);

	// tomorrow: after now, within a day, at a midnight
	time_t now = time(nullptr), m = nextMidnight(now);
	struct tm t;
	localtime_r(&m, &t);
	CHECK_EQ(m > now && m - now <= 25 * 3600, true);
	CHECK_EQ(t.tm_hour == 0 && t.tm_min == 0 && t.tm_sec == 0, true);
}

static void testBacklight()
{
	CHECK_EQ(stepBrightness(740, 1), 800);	// between steps (bananad's keys): to the next ten
	CHECK_EQ(stepBrightness(740, -1), 700);
	CHECK_EQ(stepBrightness(700, 1), 800);
	CHECK_EQ(stepBrightness(700, -1), 600);
	CHECK_EQ(stepBrightness(100, -1), 100);	// 10% at least: never off
	CHECK_EQ(stepBrightness(1000, 1), 1000);

	char dir[] = "/tmp/bp-backlight-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string d = dir;
	Backlight bl;
	bl.sysDir = d + "/sys";
	bl.store = d + "/backlight";
	for (const char* n : {"backlight0", "backlight1"})
	{
		mkdir((d + "/sys").c_str(), 0755);
		mkdir((d + "/sys/" + n).c_str(), 0755);
		std::ofstream(d + "/sys/" + n + "/max_brightness") << "1666\n";
		std::ofstream(d + "/sys/" + n + "/brightness") << "833\n";
	}
	CHECK_EQ(bl.present(Backlight::TOP), true);
	CHECK_EQ(bl.permille(Backlight::BOTTOM), 500);
	// the top (backlight1) to 70%: sysfs as bananad rounds it, the store "<top> <bottom>"
	CHECK_EQ(bl.set(Backlight::TOP, 700), true);
	std::ifstream b1(d + "/sys/backlight1/brightness");
	int v = 0;
	b1 >> v;
	CHECK_EQ(v, (1666 * 700 + 500) / 1000);
	CHECK_EQ(bl.permille(Backlight::TOP), 700);
	std::ifstream st(d + "/backlight");
	int t = 0, b = 0;
	st >> t >> b;
	CHECK_EQ(t, 700);
	CHECK_EQ(b, 500);	// the bottom as it was
	// the bottom next: the top kept from the store
	bl.set(Backlight::BOTTOM, 300);
	std::ifstream st2(d + "/backlight");
	st2 >> t >> b;
	CHECK_EQ(t == 700 && b == 300, true);
	Backlight none;
	none.sysDir = d + "/none";
	CHECK_EQ(bl.present(Backlight::TOP) && !none.present(Backlight::TOP), true);
	system(("rm -rf " + d).c_str());
}

static void testFtpList()
{
	auto m = parseMlsd("type=cdir;modify=20261107; .\r\ntype=pdir; ..\r\ntype=dir;modify=20261107100000; Yellow Album\r\n"
		"type=file;size=1234;modify=20261107100000; Sintel (trailer).mkv\r\ntype=OS.unix=slink:/x;size=3; link\r\nbad line\r\n");
	CHECK_EQ(m.size(), (size_t)3);
	CHECK_EQ(m[0].name, std::string("Yellow Album"));
	CHECK_EQ(m[0].dir, true);
	CHECK_EQ(m[0].size, (int64_t)-1);
	CHECK_EQ(m[1].name, std::string("Sintel (trailer).mkv"));
	CHECK_EQ(m[1].dir, false);
	CHECK_EQ(m[1].size, (int64_t)1234);
	CHECK_EQ(m[2].name, std::string("link"));
	CHECK_EQ(parseMlsd("").size(), (size_t)0);
	CHECK_EQ(parseMlsd("Type=DIR;Size=5; Up\n")[0].dir, true);

	auto u = parseFtpList("total 12\r\ndrwxr-xr-x    2 1000     1000         4096 Nov  7 10:00 .\r\ndrwxr-xr-x    4 1000     1000         4096 Nov  7 10:00 ..\r\n"
		"drwxr-xr-x    2 1000     1000         4096 Nov  7 10:00 My Movies\r\n"
		"-rw-r--r--    1 1000     1000      6049358 Nov  7  2025 Sintel  (trailer).mkv\r\n"
		"lrwxrwxrwx    1 root     root            9 Jan  1 00:00 latest -> Movies/\r\n"
		"lrwxrwxrwx    1 root     root            9 Jan  1 00:00 a.mp3 -> b.mp3\r\n"
		"-rw-r--r--   1 owner 12 Dec 31 23:59 nogroup.txt\r\n");
	CHECK_EQ(u.size(), (size_t)5);
	CHECK_EQ(u[0].name, std::string("My Movies"));
	CHECK_EQ(u[0].dir, true);
	CHECK_EQ(u[1].name, std::string("Sintel  (trailer).mkv"));
	CHECK_EQ(u[1].size, (int64_t)6049358);
	CHECK_EQ(u[2].name, std::string("latest"));
	CHECK_EQ(u[2].dir, true);
	CHECK_EQ(u[3].name, std::string("a.mp3"));
	CHECK_EQ(u[3].dir, false);
	CHECK_EQ(u[4].name, std::string("nogroup.txt"));
	CHECK_EQ(u[4].size, (int64_t)12);

	auto d = parseFtpList("11-07-26  10:00AM       <DIR>          Photos 2026\r\n11-07-2026  02:15PM            6049358 trailer one.mkv\r\n");
	CHECK_EQ(d.size(), (size_t)2);
	CHECK_EQ(d[0].name, std::string("Photos 2026"));
	CHECK_EQ(d[0].dir, true);
	CHECK_EQ(d[1].name, std::string("trailer one.mkv"));
	CHECK_EQ(d[1].size, (int64_t)6049358);
	CHECK_EQ(parseFtpList("garbage\r\n").size(), (size_t)0);
}

static void testNet()
{
	{
		NetServer a;
		a.host = "TONY-PC";
		a.port = 445;
		CHECK_EQ(automaticServerName(a), std::string("TONY-PC"));
		CHECK_EQ(serverName(a), std::string("TONY-PC"));
		a.share = "Media";
		CHECK_EQ(serverName(a), std::string("Media on TONY-PC"));
		a.port = 1445;
		CHECK_EQ(serverName(a), std::string("Media on TONY-PC:1445"));
		a.name = "  ";
		CHECK_EQ(serverName(a), std::string("Media on TONY-PC:1445"));
		a.name = "Living room";
		CHECK_EQ(serverName(a), std::string("Living room"));
		NetServer f;
		f.type = NetType::Ftp;
		f.port = 21;
		CHECK_EQ(serverName(f), std::string("FTP server"));
		f.host = "192.168.1.9";
		CHECK_EQ(serverName(f), std::string("192.168.1.9"));
	}

	CHECK_EQ(isNetPath("bpnet://ab12/x"), true);
	CHECK_EQ(isNetPath("/home/x"), false);
	NetPath n;
	CHECK_EQ(parseNetPath("bpnet://ab12cd34", n), true);
	CHECK_EQ(n.server, std::string("ab12cd34"));
	CHECK_EQ(n.path, std::string("/"));
	CHECK_EQ(parseNetPath("bpnet:///x", n), false);
	CHECK_EQ(parseNetPath("file:///x", n), false);
	CHECK_EQ(makeNetPath("s", "//A/./B/../C//"), std::string("bpnet://s/A/C"));
	CHECK_EQ(makeNetPath("s", "/../.."), std::string("bpnet://s/"));
	CHECK_EQ(makeNetPath("s", ""), std::string("bpnet://s/"));
	CHECK_EQ(netParent("bpnet://s/A/B"), std::string("bpnet://s/A"));
	CHECK_EQ(netParent("bpnet://s/A"), std::string("bpnet://s/"));
	CHECK_EQ(netParent("bpnet://s/"), std::string("bpnet://s/"));
	CHECK_EQ(netBaseName("bpnet://s/A/b.mkv"), std::string("b.mkv"));
	CHECK_EQ(netBaseName("bpnet://s/"), std::string(""));
	CHECK_EQ(netJoin("bpnet://s/", "A"), std::string("bpnet://s/A"));
	CHECK_EQ(netJoin("bpnet://s/A", "b c"), std::string("bpnet://s/A/b c"));
	const char* names[] = {"Sintel (trailer) #1 ?.mkv", "100%.mp4", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4.mkv", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e a.mp4"};
	for (auto nm : names)
	{
		std::string u = netJoin("bpnet://s/Share", nm);
		CHECK_EQ(u.find('?'), std::string::npos);
		CHECK_EQ(u.find('#'), std::string::npos);
		CHECK_EQ(parseNetPath(u, n), true);
		CHECK_EQ(n.path, std::string("/Share/") + nm);
		CHECK_EQ(netBaseName(u), std::string(nm));
		CHECK_EQ(netDecode(netEncode(nm)), std::string(nm));
	}
	CHECK_EQ(netEncode("a%b?c#d\n"), std::string("a%25b%3Fc%23d%0A"));
	CHECK_EQ(netDecode("100%"), std::string("100%"));
	std::string id = newServerId();
	CHECK_EQ(id.size(), (size_t)8);
	CHECK_EQ(id.find_first_not_of("0123456789abcdef"), std::string::npos);

	// servers.conf
	CHECK_EQ(defaultPort(NetType::Smb), 445);
	CHECK_EQ(defaultPort(NetType::Ftp), 21);
	CHECK_EQ(std::string(netTypeLabel(NetType::Ftp)), std::string("FTP"));
	NetServer a;
	a.id = "aaaa1111"; a.name = " NAS = [home]\nline2\\ \xed\x95\x9c "; a.host = "nas.local"; a.user = "tab\tuser";
	a.secret = "v1:abc+/="; a.share = "Media"; a.folder = "/Films"; a.lastUsed = 1700000000123LL;
	NetServer b;
	b.id = "bbbb2222"; b.name = "Cam"; b.host = "10.0.0.2"; b.port = 2121; b.type = NetType::Ftp; b.guest = true; b.ftps = true;
	std::string text = serializeServers({a, b}) + "[other x]\nname = no\n[server cccc3333]\nfuture = 1\nname = C\n";
	auto got = parseServers(text);
	CHECK_EQ(got.size(), (size_t)3);
	if (got.size() == 3)
	{
		CHECK_EQ(got[0].name, a.name);
		CHECK_EQ(got[0].user, a.user);
		CHECK_EQ(got[0].secret, a.secret);
		CHECK_EQ(got[0].folder, a.folder);
		CHECK_EQ(got[0].lastUsed, a.lastUsed);
		CHECK_EQ(got[0].port, 0);
		CHECK_EQ(got[1].port, 2121);
		CHECK_EQ(got[1].type == NetType::Ftp, true);
		CHECK_EQ(got[1].guest, true);
		CHECK_EQ(got[1].ftps, true);
		CHECK_EQ(got[2].name, std::string("C"));
	}
	CHECK_EQ(parseServers("").size(), (size_t)0);

	// secret
	std::string raw;
	for (int i = 0; i < 256; i++) raw += (char)i;
	for (size_t len : {0, 1, 2, 3, 255, 256})
	{
		std::string e = base64Encode(raw.substr(0, len)), d;
		CHECK_EQ(base64Decode(e, d), true);
		CHECK_EQ(d, raw.substr(0, len));
	}
	CHECK_EQ(base64Encode("Man"), std::string("TWFu"));
	CHECK_EQ(base64Encode("Ma"), std::string("TWE="));
	std::string tmp;
	CHECK_EQ(base64Decode("TW=u", tmp), false);
	CHECK_EQ(base64Decode("TWF", tmp), false);
	std::string k1 = deriveKey("file-key", "serial1"), k2 = deriveKey("file-key", "serial2");
	CHECK_EQ(k1.size(), (size_t)32);
	CHECK_EQ(k1 == k2, false);
	CHECK_EQ(deriveKey("file-key", "serial1") == k1, true);
	CHECK_EQ(deriveKey("file-key", "").size(), (size_t)32);
	for (std::string pw : {std::string("hunter2 \xed\x95\x9c"), std::string(""), raw})
	{
		std::string s = sealSecret(pw, k1), out = "x";
		CHECK_EQ(s.compare(0, 3, "v1:"), 0);
		CHECK_EQ(openSecret(s, k1, out), true);
		CHECK_EQ(out, pw);
		CHECK_EQ(openSecret(s, k2, out), false);
		CHECK_EQ(sealSecret(pw, k1) == s, false);	// a fresh nonce each time
	}
	std::string s = sealSecret("pw", k1), out;
	for (size_t i = 3; i < s.size(); i += 5)
	{
		std::string bad = s;
		bad[i] = bad[i] == 'A' ? 'B' : 'A';
		CHECK_EQ(openSecret(bad, k1, out), false);
	}
	CHECK_EQ(openSecret("v2:" + s.substr(3), k1, out), false);
	CHECK_EQ(openSecret("v1:AAAA", k1, out), false);
	CHECK_EQ(openSecret(s, "short", out), false);
	std::string kf = "/tmp/bp-test-key-" + std::to_string(getpid()), key, again;
	unlink(kf.c_str());
	CHECK_EQ(loadOrCreateKey(kf, key), true);
	CHECK_EQ(key.size(), (size_t)32);
	CHECK_EQ(loadOrCreateKey(kf, again), true);
	CHECK_EQ(again == key, true);
	struct stat st;
	CHECK_EQ(stat(kf.c_str(), &st), 0);
	CHECK_EQ((int)(st.st_mode & 0777), 0600);
	unlink(kf.c_str());

	// sidecar
	std::vector<std::string> dir = {"movie.mkv", "movie.srt", "Movie.eng.forced.ASS", "movie - English.srt", "other.srt", "movie.nfo", "movie.idx", "movie.sub"};
	auto subs = subtitleFilesFor("movie.mkv", dir);
	CHECK_EQ(subs.size(), (size_t)5);
	CHECK_EQ(subs[0], std::string("movie.srt"));
	CHECK_EQ(subs[1], std::string("Movie.eng.forced.ASS"));
	CHECK_EQ(subtitleFilesFor("none.mkv", dir).size(), (size_t)0);
	CHECK_EQ(subtitleFilesFor("", dir).size(), (size_t)0);
	CHECK_EQ(coverFileFor({"a.jpg", "Folder.JPG", "cover.png"}), std::string("cover.png"));
	CHECK_EQ(coverFileFor({"x.mp3", ".folder.jpg"}), std::string(".folder.jpg"));
	CHECK_EQ(coverFileFor({"cover.txt", "photo.jpg"}), std::string(""));
}

static void testKeyboard()
{
	// the kit's keyboard: the number row (10), three letter rows (10, 9, 7) and a bottom row of three toggles
	// (Shift, 123, #+=), Space, Clear, Del, Done. The field's own area (ui_keyboard.cpp): all of it, the note's
	// line too, above the hint bar
	lay::Keyboard k = lay::keyboard({16, 84, 608, 330}, {}, KeyPad::rows(), 3);
	CHECK_EQ(lay::keyboardKeys(k), 36 + 7);
	CHECK_EQ((int)k.rows.size(), 4);
	CHECK_EQ((int)k.rows[0].size(), 10);
	CHECK_EQ(k.note.y + k.note.h <= lay::PANEL_H - lay::HINTS_H, true);
	CHECK_EQ(k.rows[0][0].h >= 44, true);
	// the bottom row: left edge to right edge, 5 apart, none over another; a toggle, Clear and Del one width (their
	// word and a cap fit), Space what is left and no narrower than they. Search's (two toggles, in the shell's body) the same
	for (int toggles = 2; toggles <= 3; toggles++)
	{
		lay::Box area = toggles == 3 ? lay::Box{16, 84, 608, 400} : lay::Box{lay::shell().body.x + 16, 58, lay::shell().body.w - 32, 400};
		lay::Keyboard kb = lay::keyboard(area, {}, KeyPad::rows(), toggles);
		CHECK_EQ((int)kb.bottom.size(), toggles + 4);
		CHECK_EQ(kb.bottom.front().x, area.x);
		CHECK_EQ(kb.bottom.back().x + kb.bottom.back().w, area.x + area.w);
		for (size_t i = 1; i < kb.bottom.size(); i++)
			CHECK_EQ(kb.bottom[i].x, kb.bottom[i - 1].x + kb.bottom[i - 1].w + lay::KB_GAP);
		for (int i = 0; i < toggles; i++) CHECK_EQ(kb.bottom[i].w, lay::KB_TOGGLE_W);
		CHECK_EQ(kb.bottom[toggles + 1].w, lay::KB_TOGGLE_W);
		CHECK_EQ(kb.bottom[toggles + 2].w, lay::KB_TOGGLE_W);
		CHECK_EQ(kb.bottom[toggles].w >= lay::KB_TOGGLE_W, true);	// Space: never the narrowest
		CHECK_EQ(kb.bottom.back().w, lay::KB_DONE_W);
		for (auto& row : kb.rows)
			for (auto& r : row) CHECK_EQ(r.x >= area.x && r.x + r.w <= area.x + area.w, true);
	}

	// the key pad both keyboards share: the number row on every layer; Shift a toggle that stays on, not a layer
	KeyPad pad;
	TextEdit typed;
	const int Q = KeyPad::DIGITS;	// the letters' first key
	CHECK_EQ(pad.keys(), 36 + 7);
	CHECK_EQ(pad.keys(), lay::keyboardKeys(k));
	CHECK_EQ(pad.label(0), std::string("1"));
	CHECK_EQ(pad.label(9), std::string("0"));
	CHECK_EQ(pad.label(Q), std::string("q"));
	int shift = pad.keyOf(KeyPad::Shift), marks = pad.keyOf(KeyPad::Symbols), more = pad.keyOf(KeyPad::More);
	CHECK_EQ(shift, 36);
	CHECK_EQ(pad.lit(shift), false);
	pad.press(shift, typed);
	CHECK_EQ(pad.lit(shift), true);
	CHECK_EQ(pad.label(Q), std::string("Q"));
	CHECK_EQ(pad.label(0), std::string("1"));	// a digit has no capital
	pad.press(Q, typed);
	pad.press(Q + 1, typed);	// still on after a letter: a toggle, not a one-shot
	CHECK_EQ(typed.text, std::string("QW"));
	CHECK_EQ(pad.lit(shift), true);
	pad.press(shift, typed);
	pad.press(Q + 2, typed);
	pad.press(6, typed);
	CHECK_EQ(typed.text, std::string("QWe7"));
	// 123 and #+= toggle too, one at a time; again: the letters. The digits stay where they are under both, and
	// neither layer repeats them. Shift from the marks: the letters, in capitals
	pad.press(marks, typed);
	CHECK_EQ(pad.lit(marks), true);
	CHECK_EQ(pad.label(Q), std::string("-"));
	CHECK_EQ(pad.label(0), std::string("1"));
	for (int i = Q; i < KeyPad::CHARS; i++) CHECK_EQ(isdigit((unsigned char)pad.label(i)[0]) != 0, false);
	pad.press(more, typed);
	CHECK_EQ(pad.lit(marks), false);
	CHECK_EQ(pad.lit(more), true);
	CHECK_EQ(pad.label(Q), std::string("{"));
	CHECK_EQ(pad.label(9), std::string("0"));
	pad.press(more, typed);
	CHECK_EQ(pad.label(Q), std::string("q"));
	// every printable ASCII mark is on one of the two marks layers (a password's)
	{
		std::string all;
		for (int layer = 1; layer <= 2; layer++)
		{
			pad.layer = layer;
			for (int i = Q; i < KeyPad::CHARS; i++) all += pad.label(i);
		}
		pad.layer = 0;
		for (char c = '!'; c <= '~'; c++)
			if (!isalnum((unsigned char)c)) CHECK_EQ(all.find(c) != std::string::npos, true);
	}
	pad.press(marks, typed);
	pad.press(shift, typed);
	CHECK_EQ(pad.label(Q), std::string("Q"));
	pad.press(shift, typed);
	// Space, Del, Clear, Done; every bottom key has a word, and all but #+= a button
	pad.press(pad.keyOf(KeyPad::Space), typed);
	CHECK_EQ(typed.text, std::string("QWe7 "));
	pad.press(pad.keyOf(KeyPad::Delete), typed);
	CHECK_EQ(typed.text, std::string("QWe7"));
	CHECK_EQ(pad.press(pad.keyOf(KeyPad::Clear), typed), false);
	CHECK_EQ(typed.text, std::string(""));
	CHECK_EQ(typed.caret, (size_t)0);
	CHECK_EQ(pad.press(pad.keyOf(KeyPad::Done), typed), true);
	for (int i = KeyPad::CHARS; i < pad.keys(); i++)
	{
		CHECK_EQ(pad.label(i).empty(), false);
		CHECK_EQ(std::string(pad.button(i)).empty(), pad.role(i) == KeyPad::More);
	}
	CHECK_EQ(std::string(pad.button(pad.keyOf(KeyPad::Clear))), std::string("L2"));
	// a length limit, a port's digits (the number row, no layer needed), and the layers by L3 (round)
	typed.set("abc");
	pad.press(Q, typed, 3);
	pad.press(pad.keyOf(KeyPad::Space), typed, 3);
	CHECK_EQ(typed.text, std::string("abc"));
	typed.set("");
	pad.press(Q, typed, 0, true);
	pad.press(pad.keyOf(KeyPad::Space), typed, 0, true);
	pad.press(0, typed, 0, true);
	CHECK_EQ(typed.text, std::string("1"));
	pad.stepLayer();
	pad.stepLayer();
	CHECK_EQ(pad.layer, 2);
	pad.stepLayer();
	CHECK_EQ(pad.layer, 0);
	// Search's: no #+= key, the rest in the same order
	KeyPad two;
	two.more = false;
	CHECK_EQ(two.keys(), 36 + 6);
	CHECK_EQ(two.keyOf(KeyPad::More), -1);
	CHECK_EQ(two.role(38), KeyPad::Space);
	CHECK_EQ(two.role(41), KeyPad::Done);
	two.stepLayer();
	two.stepLayer();
	CHECK_EQ(two.layer, 0);
	// a finger on a key: its number; on the field: none
	CHECK_EQ(lay::keyboardHit(k, k.rows[0][0].x + 2, k.rows[0][0].y + 2), 0);
	CHECK_EQ(lay::keyboardHit(k, k.rows[1][0].x + 2, k.rows[1][0].y + 2), 10);
	CHECK_EQ(lay::keyboardHit(k, k.bottom.back().x + 2, k.bottom.back().y + 2), 42);
	CHECK_EQ(lay::keyboardHit(k, k.field.x + 2, k.field.y + 2), -1);
	// right from the row's last key: round to its first; left from the first: round to the last
	CHECK_EQ(lay::keyboardMove(k, 9, 1, 0), 0);
	CHECK_EQ(lay::keyboardMove(k, 0, -1, 0), 9);
	// up from the number row stays; down from 1 lands on the key under it (q), down from the last row stays
	CHECK_EQ(lay::keyboardMove(k, 0, 0, -1), 0);
	CHECK_EQ(lay::keyboardMove(k, 0, 0, 1), 10);
	CHECK_EQ(lay::keyboardMove(k, 42, 0, 1), 42);
	// from the bottom row, up goes to the letters' last row
	CHECK_EQ(lay::keyboardMove(k, 42, 0, -1) >= 29 && lay::keyboardMove(k, 42, 0, -1) < 36, true);

	TextEdit t;
	t.set("ab");
	t.insert("c");
	CHECK_EQ(t.text, std::string("abc"));
	t.left();
	t.left();
	t.insert("\xc3\xa9");	// é: two bytes
	CHECK_EQ(t.text, std::string("a\xc3\xa9" "bc"));
	t.backspace();	// the whole é
	CHECK_EQ(t.text, std::string("abc"));
	t.set("x\xc3\xa9");
	t.left();	// before é, not inside it
	CHECK_EQ(t.caret, (size_t)1);
	t.right();
	CHECK_EQ(t.caret, (size_t)3);
	t.backspace();
	t.backspace();
	t.backspace();	// nothing left: nothing happens
	CHECK_EQ(t.text, std::string(""));
}

static void testEq()
{
	// gains round-trip
	const EqGains& bass = builtinEqPresets()[1].gains;
	CHECK_EQ(builtinEqPresets()[1].name, std::string("Bass Boost"));
	CHECK_EQ(builtinEqPresets().size(), (size_t)12);
	CHECK_EQ(formatEqGains(bass), std::string("3,5,5,3,1,0,0,0,0,0"));
	EqGains g;
	CHECK_EQ(parseEqGains("3,5,5,3,1,0,0,0,0,0", g), true);
	CHECK_EQ(g == bass, true);
	EqGains frac{-3.5, 0.5, 12, -12, 0.1, 0, 0, 0, 0, 7.3};
	EqGains back;
	CHECK_EQ(parseEqGains(formatEqGains(frac), back), true);
	CHECK_EQ(back == frac, true);
	// bad strings leave the gains alone
	EqGains keep = bass, bad = bass;
	const char* BAD[] = {"1,2,3,4,5,6,7,8,9", "1,2,3,4,5,6,7,8,9,10,11", "abc", "1,,2,3,4,5,6,7,8,9", "nan,0,0,0,0,0,0,0,0,0",
		"1,2,3,4,5,6,7,8,9,x", "1,2,3,4,5,6,7,8,9,10,", "", "inf,0,0,0,0,0,0,0,0,0"};
	for (const char* b : BAD)
	{
		CHECK_EQ(parseEqGains(b, bad), false);
		CHECK_EQ(bad == keep, true);
	}
	// clamping
	CHECK_EQ(clampEqGain(20), 12.0);
	CHECK_EQ(clampEqGain(-20), -12.0);
	CHECK_EQ(clampEqGain(1.26), 1.3);
	CHECK_EQ(clampEqGain(0.04), 0.0);
	CHECK_EQ(parseEqGains("99,-99,0,0,0,0,0,0,0,0", g), true);
	CHECK_EQ(g[0] == 12 && g[1] == -12, true);
	// the filter
	CHECK_EQ(eqFlat(EqGains{}), true);
	CHECK_EQ(eqFilterString(EqGains{}), std::string(""));
	// a song's af starts with its input brought to 44.1/48 kHz (the EQ, effect and speed work at that rate; the af's
	// output rate then never changes with the EQ, which would reopen the sound output)
	CHECK_EQ(afInputFilter(), std::string("@bpin:lavfi=[aformat=sample_rates=44100|48000]"));
	CHECK_EQ(eqFlat(bass), false);
	CHECK_EQ(eqBandTarget(3), std::string("equalizer@b3"));
	std::string pre = eqPreGainArg(bass);
	CHECK_EQ(pre.size() > 3 && pre[0] == '-' && pre.substr(pre.size() - 2) == "dB", true);
	std::string want = "@bpeq:lavfi=[aformat=sample_fmts=fltp,volume@pre=volume=" + pre + ":precision=float"
		",equalizer@b0=f=31:t=o:w=1:g=3.0:precision=f64,equalizer@b1=f=62:t=o:w=1:g=5.0:precision=f64"
		",equalizer@b2=f=125:t=o:w=1:g=5.0:precision=f64,equalizer@b3=f=250:t=o:w=1:g=3.0:precision=f64"
		",equalizer@b4=f=500:t=o:w=1:g=1.0:precision=f64,equalizer@b5=f=1000:t=o:w=1:g=0.0:precision=f64"
		",equalizer@b6=f=2000:t=o:w=1:g=0.0:precision=f64,equalizer@b7=f=4000:t=o:w=1:g=0.0:precision=f64"
		",equalizer@b8=f=8000:t=o:w=1:g=0.0:precision=f64,equalizer@b9=f=16000:t=o:w=1:g=0.0:precision=f64]";
	CHECK_EQ(eqFilterString(bass), want);
	EqGains cut = builtinEqPresets()[2].gains;
	CHECK_EQ(eqPreGainArg(cut), std::string("0.0dB"));	// a cut only: nothing to take off (and no "-0.0")
	// a lone band: the response at its centre is its gain
	for (int i = 0; i < EQ_BANDS; i++)
		for (double gain : {-12.0, -6.0, 3.0, 12.0})
		{
			EqGains one{};
			one[i] = gain;
			CHECK_EQ(std::fabs(eqResponseDb(one, EQ_FREQS[i]) - gain) < 0.01, true);
		}
	EqGains none{};
	CHECK_EQ(eqResponseDb(none, 1000), 0.0);
	// far from the band it hardly acts
	EqGains lone{};
	lone[5] = 6;
	CHECK_EQ(std::fabs(eqResponseDb(lone, 31)) < 0.3, true);
	double peak = eqPeakDb(bass);
	CHECK_EQ(peak > 6 && peak < 7, true);
	// the pre-gain takes the peak off
	CHECK_EQ(std::fabs(atof(pre.c_str()) + peak) < 0.1, true);
	// names
	std::vector<EqPreset> user;
	EqPreset mine;
	mine.name = "My car";
	user.push_back(mine);
	CHECK_EQ((int)checkEqPresetName("Road trip", user), (int)EqNameError::None);
	CHECK_EQ((int)checkEqPresetName("  Road trip  ", user), (int)EqNameError::None);
	CHECK_EQ((int)checkEqPresetName("", user), (int)EqNameError::Empty);
	CHECK_EQ((int)checkEqPresetName("   ", user), (int)EqNameError::Empty);
	CHECK_EQ((int)checkEqPresetName(std::string(24, 'a'), user), (int)EqNameError::None);
	CHECK_EQ((int)checkEqPresetName(std::string(25, 'a'), user), (int)EqNameError::TooLong);
	CHECK_EQ((int)checkEqPresetName("a\x01" "b", user), (int)EqNameError::BadChar);
	CHECK_EQ((int)checkEqPresetName("Rock", user), (int)EqNameError::Builtin);
	CHECK_EQ((int)checkEqPresetName("rOCK", user), (int)EqNameError::Builtin);
	CHECK_EQ((int)checkEqPresetName("Custom", user), (int)EqNameError::Builtin);
	CHECK_EQ((int)checkEqPresetName("my CAR", user), (int)EqNameError::Taken);
	CHECK_EQ((int)checkEqPresetName("My car", user, "My car"), (int)EqNameError::None);	// rename to itself
	CHECK_EQ((int)checkEqPresetName("MY CAR", user, "My car"), (int)EqNameError::None);	// or its case
	CHECK_EQ((int)checkEqPresetName("Rock", user, "My car"), (int)EqNameError::Builtin);
	user.push_back(EqPreset{"Other", {}, false});
	CHECK_EQ((int)checkEqPresetName("other", user, "My car"), (int)EqNameError::Taken);
	CHECK_EQ((int)checkEqPresetName("Caf\xc3\xa9", user), (int)EqNameError::None);
	// the store
	EqPresetStore st;
	st.parse("# banana-player: presets\r\n"
		"1\t2\t3\t4\t5\t6\t7\t8\t9\t10\tZed\r\n"
		"# a comment\n"
		"1\t2\t3\tshort line\n"
		"0\t0\t0\t0\t0\t0\t0\t0\t0\tx\tnine gains\n"
		"20\t-20\t0\t0\t0\t0\t0\t0\t0\t0\tClamped\n"
		"1\t1\t1\t1\t1\t1\t1\t1\t1\t1\tzed\n"
		"2\t2\t2\t2\t2\t2\t2\t2\t2\t2\tRock\n"
		"0\t0\t0\t0\t0\t0\t0\t0\t0\t0\tbad\x01name\n"
		"0\t0\t0\t0\t0\t0\t0\t0\t0\t3\tCaf\xc3\xa9\n"
		"0\t0\t0\t0\t0\t0\t0\t0\t0\t4\ta=b # c\n");
	CHECK_EQ(st.user().size(), (size_t)5);
	CHECK_EQ(st.all().size(), builtinEqPresets().size() + 5);
	CHECK_EQ(st.all()[0].name, std::string("Flat"));	// built-ins first
	CHECK_EQ(st.all()[0].builtin, true);
	CHECK_EQ(st.find("Zed") != nullptr && st.find("Zed")->gains[9] == 10, true);	// the first duplicate stays
	CHECK_EQ(st.find("Zed")->builtin, false);
	CHECK_EQ(st.find("Clamped") != nullptr && st.find("Clamped")->gains[0] == 12 && st.find("Clamped")->gains[1] == -12, true);
	CHECK_EQ(st.find("Rock (2)") != nullptr && st.find("Rock (2)")->gains[0] == 2, true);
	CHECK_EQ(st.find("Rock")->builtin, true);
	CHECK_EQ(st.find("Caf\xc3\xa9") != nullptr, true);
	CHECK_EQ(st.find("a=b # c") != nullptr, true);
	CHECK_EQ(st.find("badname") == nullptr, true);
	std::vector<std::string> order;
	for (auto& p : st.user()) order.push_back(p.name);
	CHECK_EQ(order == std::vector<std::string>({"a=b # c", "Caf\xc3\xa9", "Clamped", "Rock (2)", "Zed"}), true);	// alphabetical
	EqPresetStore again;
	again.parse(st.serialize());
	CHECK_EQ(again.user().size(), st.user().size());
	bool same = again.user().size() == st.user().size();
	for (size_t i = 0; same && i < st.user().size(); i++)
		same = again.user()[i].name == st.user()[i].name && again.user()[i].gains == st.user()[i].gains;
	CHECK_EQ(same, true);
	CHECK_EQ(st.serialize().rfind("# banana-player:", 0), (size_t)0);
	// put / rename / remove
	EqPresetStore ps;
	CHECK_EQ((int)ps.put("Rock", bass), (int)EqNameError::Builtin);
	CHECK_EQ((int)ps.put("  My car ", bass), (int)EqNameError::None);
	CHECK_EQ(ps.find("My car") != nullptr, true);
	CHECK_EQ((int)ps.put("My car", cut), (int)EqNameError::None);	// overwrites
	CHECK_EQ(ps.user().size(), (size_t)1);
	CHECK_EQ(ps.find("My car")->gains == cut, true);
	CHECK_EQ((int)ps.put("Alpha", bass), (int)EqNameError::None);
	CHECK_EQ(ps.user()[0].name, std::string("Alpha"));
	CHECK_EQ((int)ps.rename("My car", "alpha"), (int)EqNameError::Taken);
	CHECK_EQ((int)ps.rename("My car", "MY CAR"), (int)EqNameError::None);
	CHECK_EQ((int)ps.rename("MY CAR", "Rock"), (int)EqNameError::Builtin);
	CHECK_EQ((int)ps.rename("MY CAR", "Car"), (int)EqNameError::None);
	CHECK_EQ(ps.find("Car") != nullptr && ps.find("MY CAR") == nullptr, true);
	CHECK_EQ(ps.remove("Car"), true);
	CHECK_EQ(ps.remove("Car"), false);
	CHECK_EQ(ps.remove("Rock"), false);
	CHECK_EQ(ps.all().size(), builtinEqPresets().size() + 1);
	// settings
	Settings ed = parseSettings("");
	CHECK_EQ(ed.eqOn, false);
	CHECK_EQ(ed.eqPreset, std::string("Flat"));
	CHECK_EQ(ed.eqOrigin, std::string(""));
	CHECK_EQ(eqFlat(ed.eqGains), true);
	Settings es;
	es.eqOn = true;
	es.eqPreset = "";	// Custom
	es.eqOrigin = "Bass Boost";
	es.eqGains = frac;
	Settings eb = parseSettings(serializeSettings(es));
	CHECK_EQ(eb.eqOn, true);
	CHECK_EQ(eb.eqPreset, std::string(""));
	CHECK_EQ(eb.eqOrigin, std::string("Bass Boost"));
	CHECK_EQ(eb.eqGains == frac, true);
	es.eqPreset = "a=b # c";
	CHECK_EQ(parseSettings(serializeSettings(es)).eqPreset, std::string("a=b # c"));
	CHECK_EQ(parseSettings("eq-gains = 1,2,3\n").eqGains == EqGains{}, true);	// a bad curve: flat
	CHECK_EQ(parseSettings("eq = maybe\n").eqOn, false);
}

static double wavRms(const std::string& w, size_t from, size_t to)
{
	// 16-bit stereo: frames of 4 bytes after the 44-byte header
	double sum = 0;
	for (size_t i = from; i < to; i++)
	{
		const unsigned char* p = (const unsigned char*)w.data() + 44 + i * 4;
		for (int c = 0; c < 2; c++) sum += (double)(int16_t)(p[c * 2] | p[c * 2 + 1] << 8) * (int16_t)(p[c * 2] | p[c * 2 + 1] << 8);
	}
	return std::sqrt(sum / ((to - from) * 2));
}

static void testSoundFx()
{
	// names and keys round-trip
	CHECK_EQ(std::string(soundFxName(SoundFx::Hall)), std::string("Concert hall"));
	CHECK_EQ(std::string(soundFxName(SoundFx::Wide)), std::string("Wide stereo"));
	for (int i = 0; i < SOUNDFX_COUNT; i++) CHECK_EQ(soundFxFromKey(soundFxKey((SoundFx)i)) == (SoundFx)i, true);
	CHECK_EQ(soundFxFromKey("nonsense") == SoundFx::None, true);
	CHECK_EQ(std::string(soundFxKey(SoundFx::Headphones)), std::string("headphones"));

	// the impulse responses: a RIFF header that says what it holds, the same bytes every time
	for (SoundFx fx : {SoundFx::Room, SoundFx::Hall, SoundFx::Church, SoundFx::Cave})
	{
		std::string w = soundFxIrWav(fx);
		CHECK_EQ(w.size() > 44, true);
		CHECK_EQ(w.size() < 1000000, true);
		CHECK_EQ(w.substr(0, 4), std::string("RIFF"));
		CHECK_EQ(w.substr(8, 8), std::string("WAVEfmt "));
		auto u32 = [&](size_t at) { return (uint32_t)((unsigned char)w[at] | (unsigned char)w[at + 1] << 8 | (unsigned char)w[at + 2] << 16 | (uint32_t)(unsigned char)w[at + 3] << 24); };
		CHECK_EQ(u32(4), (uint32_t)(w.size() - 8));
		CHECK_EQ(u32(24), (uint32_t)48000);
		CHECK_EQ(u32(40), (uint32_t)(w.size() - 44));
		CHECK_EQ(w == soundFxIrWav(fx), true);
		// it dies away: the last tenth far below the first
		size_t frames = (w.size() - 44) / 4;
		double first = wavRms(w, 0, frames / 10), last = wavRms(w, frames - frames / 10, frames);
		CHECK_EQ(last * 30 < first, true);
	}
	CHECK_EQ(soundFxIrWav(SoundFx::Room) == soundFxIrWav(SoundFx::Hall), false);
	CHECK_EQ(soundFxIrWav(SoundFx::Room).size() < soundFxIrWav(SoundFx::Hall).size(), true);
	for (SoundFx fx : {SoundFx::None, SoundFx::Wide, SoundFx::Headphones}) CHECK_EQ(soundFxIrWav(fx), std::string(""));

	// the filters
	CHECK_EQ(soundFxFilter(SoundFx::None, "/x/ir.wav"), std::string(""));
	CHECK_EQ(soundFxFilter(SoundFx::Headphones, ""), std::string("@bpfx:lavfi=[crossfeed]"));
	CHECK_EQ(soundFxFilter(SoundFx::Wide, ""), std::string("@bpfx:lavfi=[volume=-2.5dB,extrastereo=m=1.6:c=0,alimiter=limit=0.98:level=0]"));
	CHECK_EQ(soundFxFilter(SoundFx::Hall, "/s/ir-hall.wav"),
		std::string("@bpfx:lavfi=[amovie=/s/ir-hall.wav[ir];[in][ir]afir=minp=1024:dry=7.3:wet=7.3,alimiter=limit=0.98:level=0]"));
	CHECK_EQ(soundFxFilter(SoundFx::Room, "/s/ir-room.wav"),
		std::string("@bpfx:lavfi=[amovie=/s/ir-room.wav[ir];[in][ir]afir=minp=1024:dry=4.5:wet=4.5,alimiter=limit=0.98:level=0]"));
	// a path with the graph's own characters, escaped as an option's value and then in the graph
	CHECK_EQ(soundFxFilter(SoundFx::Cave, "/a b:c,d[e];f'g/ir.wav"),
		std::string("@bpfx:lavfi=[amovie=/a b\\\\:c\\,d\\[e\\]\\;f\\\\\\'g/ir.wav[ir];[in][ir]afir=minp=1024:dry=7.6:wet=7.6,alimiter=limit=0.98:level=0]"));

	// the setting: written, read back, none when absent or unknown
	Settings s;
	CHECK_EQ(s.soundFx == SoundFx::None, true);
	s.soundFx = SoundFx::Church;
	CHECK_EQ(serializeSettings(s).find("sound-effect = church\n") != std::string::npos, true);
	CHECK_EQ(parseSettings(serializeSettings(s)).soundFx == SoundFx::Church, true);
	CHECK_EQ(parseSettings("eq = on\n").soundFx == SoundFx::None, true);
	CHECK_EQ(parseSettings("sound-effect = bogus\n").soundFx == SoundFx::None, true);
}

static std::vector<PlaylistEntry> plv(const char* names)
{
	std::vector<PlaylistEntry> v;
	for (const char* p = names; *p; p++)
	{
		PlaylistEntry e;
		e.path = std::string("/m/") + *p + ".mp4";
		e.title = std::string(1, *p);
		v.push_back(e);
	}
	return v;
}

static std::string plj(const std::vector<PlaylistEntry>& v)
{
	std::string s;
	for (const auto& e : v) s += e.title;
	return s;
}

static std::string plr(const std::vector<int>& r)
{
	std::string s;
	for (int i : r) s += std::to_string(i) + ",";
	return s;
}

static void testLiked(PlaylistStore& st, const std::string& dir)
{
	using namespace bp;
	CHECK_EQ(st.likedFile(), dir + "/.liked.m3u");
	CHECK_EQ(st.isBuiltinFile(st.likedFile()), true);
	CHECK_EQ(st.isBuiltinFile(dir + "/Extra.m3u8"), false);
	auto li = st.list();
	CHECK_EQ(li[0].builtin, true);
	CHECK_EQ(li[0].name, std::string("Liked"));
	for (size_t i = 1; i < li.size(); i++) CHECK_EQ(li[i].builtin, false);
	CHECK_EQ(st.addTargets().size(), li.size() - 1);
	for (const auto& i : st.addTargets()) CHECK_EQ(i.file != st.likedFile(), true);
	// a user's own "Liked" is refused (the built-in holds the name), and can't land on the reserved file
	std::string f;
	CHECK_EQ(st.create("liked", f) == PlNameError::Taken, true);
	// ...but one that already exists as a file coexists with it
	writeFileAtomic(dir + "/Liked.m3u", "#EXTM3U\n/m/own.mp4\n");
	CHECK_EQ(st.isLiked("/m/own.mp4"), false);
	CHECK_EQ(st.list().size(), li.size() + 1);

	CHECK_EQ(st.isLiked("/m/a.mp3"), false);
	CHECK_EQ(st.setLiked("/m/a.mp3", "A", 10, true), true);
	CHECK_EQ(st.setLiked("/m/b.mkv", "", -1, true), true);
	CHECK_EQ(st.setLiked("/m/a.mp3", "A", 10, true), true);	// twice: nothing
	CHECK_EQ(st.isLiked("/m/a.mp3"), true);
	CHECK_EQ(st.likedCount(), 2);
	CHECK_EQ(st.list()[0].count, 2);
	Playlist pl;
	int skp;
	CHECK_EQ(st.load(st.likedFile(), pl, skp), true);
	CHECK_EQ(pl.entries.size(), size_t(2));
	CHECK_EQ(pl.entries[0].path, std::string("/m/b.mkv"));	// newest first
	CHECK_EQ(pl.entries[0].title, std::string("b"));
	CHECK_EQ(pl.entries[1].path, std::string("/m/a.mp3"));
	CHECK_EQ(pl.entries[1].title, std::string("A"));
	CHECK_EQ(st.containsPath(st.likedFile(), "/m/a.mp3"), true);
	CHECK_EQ(st.containsPath(st.likedFile(), "/m/zz.mp3"), false);
	// photos, non-media, relative paths
	CHECK_EQ(st.setLiked("/m/p.jpg", "", -1, true), false);
	CHECK_EQ(st.setLiked("/m/notes.txt", "", -1, true), false);
	CHECK_EQ(st.setLiked("rel/a.mp3", "", -1, true), false);
	CHECK_EQ(st.setLiked("", "", -1, true), false);
	CHECK_EQ(st.isLiked("/m/p.jpg"), false);
	// network
	CHECK_EQ(st.setLiked("bpnet://srv/Music/s.flac", "S", -1, true), true);
	CHECK_EQ(st.isLiked("bpnet://srv/Music/s.flac"), true);
	CHECK_EQ(st.setLiked("bpnet://srv/Music/s.flac", "", -1, false), true);
	CHECK_EQ(st.isLiked("bpnet://srv/Music/s.flac"), false);
	// unlike removes every copy (a hand-edited file may hold two)
	Playlist dup;
	dup.file = st.likedFile();
	dup.name = "Liked";
	dup.entries = {{"/m/d.mp3", "d", -1}, {"/m/e.mp3", "e", -1}, {"/m/d.mp3", "d", -1}};
	CHECK_EQ(st.save(dup), true);
	CHECK_EQ(st.isLiked("/m/d.mp3"), true);	// the cache followed the save
	CHECK_EQ(st.setLiked("/m/d.mp3", "", -1, false), true);
	CHECK_EQ(st.isLiked("/m/d.mp3"), false);
	CHECK_EQ(st.likedCount(), 1);
	CHECK_EQ(st.setLiked("/m/never.mp3", "", -1, false), true);	// unliking what isn't liked: nothing
	// at: back in its place (an Undo), clamped to the end; nothing fell off
	std::string none2 = "x";
	CHECK_EQ(st.setLiked("/m/u.mp3", "", -1, true, 1, &none2), true);
	CHECK_EQ(none2, std::string());
	CHECK_EQ(st.setLiked("/m/v.mp3", "", -1, true, 99), true);
	CHECK_EQ(st.load(st.likedFile(), pl, skp), true);
	CHECK_EQ(pl.entries.size(), size_t(3));
	CHECK_EQ(pl.entries[0].path, std::string("/m/e.mp3"));
	CHECK_EQ(pl.entries[1].path, std::string("/m/u.mp3"));
	CHECK_EQ(pl.entries[2].path, std::string("/m/v.mp3"));
	st.setLiked("/m/u.mp3", "", -1, false);
	st.setLiked("/m/v.mp3", "", -1, false);
	// can't be renamed or deleted
	std::string nf;
	CHECK_EQ(st.rename(st.likedFile(), "Faves", nf) == PlNameError::Builtin, true);
	CHECK_EQ(st.remove(st.likedFile()), false);
	CHECK_EQ(access(st.likedFile().c_str(), F_OK) == 0, true);
	// the cap: the oldest fall off
	dup.entries.clear();
	for (size_t i = 0; i < PL_MAX_ENTRIES; i++) dup.entries.push_back({"/m/s" + std::to_string(i) + ".mp3", "", -1});
	CHECK_EQ(st.save(dup), true);
	std::string fell;
	CHECK_EQ(st.setLiked("/m/new.mp3", "", -1, true, 0, &fell), true);
	CHECK_EQ(fell, "/m/s" + std::to_string(PL_MAX_ENTRIES - 1) + ".mp3");	// said, for the web
	CHECK_EQ(st.likedCount(), int(PL_MAX_ENTRIES));
	CHECK_EQ(st.isLiked("/m/new.mp3"), true);
	CHECK_EQ(st.isLiked("/m/s" + std::to_string(PL_MAX_ENTRIES - 1) + ".mp3"), false);
	// a fresh store reads the same file; with no folder, nothing
	PlaylistStore again(dir);
	CHECK_EQ(again.isLiked("/m/new.mp3"), true);
	PlaylistStore none("");
	CHECK_EQ(none.list().size(), size_t(0));
	CHECK_EQ(none.setLiked("/m/a.mp3", "", -1, true), false);
	CHECK_EQ(none.isLiked("/m/a.mp3"), false);
}

static void testPlaylists()
{
	// round trip, quoted commas
	Playlist p;
	p.name = "Road trip";
	p.entries = {{"/m/a.mp4", "A, \"quoted, comma\"", 61}, {"bpnet://ab12cd34/Music/b.flac", "b", -1}, {"/m/a.mp4", "again", 3}};
	Playlist q;
	int sk = 0;
	CHECK_EQ(parseM3u(serializeM3u(p), "/x", q, sk), true);
	CHECK_EQ(sk, 0);
	CHECK_EQ(q.name, std::string("Road trip"));
	CHECK_EQ(q.entries.size(), size_t(3));
	CHECK_EQ(q.entries[0].title, std::string("A, \"quoted, comma\""));
	CHECK_EQ(q.entries[0].duration, 61.0);
	CHECK_EQ(q.entries[1].path, std::string("bpnet://ab12cd34/Music/b.flac"));
	CHECK_EQ(q.entries[1].duration, -1.0);
	CHECK_EQ(q.entries[2].path, std::string("/m/a.mp4"));	// duplicates kept
	CHECK_EQ(serializeM3u(q), serializeM3u(p));

	// attribute-style EXTINF with a quoted comma
	Playlist at;
	parseM3u("#EXTINF:10 tvg-name=\"x,y\",Real title\n/m/a.mp4\n", "", at, sk);
	CHECK_EQ(at.entries[0].title, std::string("Real title"));

	// CRLF + BOM; comments and blanks; orphan #EXTINF applies to the next path only
	Playlist c;
	parseM3u("\xEF\xBB\xBF#EXTM3U\r\n#PLAYLIST:Crlf\r\n\r\n# a comment\r\n#EXTINF:5,Five\r\n/m/a.mp4\r\n/m/b.mp4\r\n", "", c, sk);
	CHECK_EQ(c.name, std::string("Crlf"));
	CHECK_EQ(c.entries.size(), size_t(2));
	CHECK_EQ(c.entries[0].title, std::string("Five"));
	CHECK_EQ(c.entries[1].title, std::string("b"));
	CHECK_EQ(c.entries[1].duration, -1.0);
	Playlist o;
	parseM3u("#EXTINF:9,Orphan\n#EXTINF:7,Real\n/m/a.mp4\n/m/b.mp4\n", "", o, sk);
	CHECK_EQ(o.entries[0].title, std::string("Real"));
	CHECK_EQ(o.entries[1].title, std::string("b"));
	CHECK_EQ(o.entries[1].duration, -1.0);

	// relative, file://, stem as the name
	Playlist r;
	r.file = "/state/playlists/Weekend.m3u";
	parseM3u("sub/c.mkv\n/abs/d.mp3\nfile:///sd/My%20Movies/e.mp4\nfile://localhost/sd/f.mp4\n", "/state/playlists", r, sk);
	CHECK_EQ(r.name, std::string("Weekend"));
	CHECK_EQ(r.entries.size(), size_t(4));
	CHECK_EQ(r.entries[0].path, std::string("/state/playlists/sub/c.mkv"));
	CHECK_EQ(r.entries[2].path, std::string("/sd/My Movies/e.mp4"));
	CHECK_EQ(r.entries[3].path, std::string("/sd/f.mp4"));
	CHECK_EQ(sk, 0);

	// photos, .txt, http:// skipped and counted
	Playlist s;
	parseM3u("/m/a.jpg\n/m/b.txt\nhttp://x/y.mp4\n/m/ok.mp4\nbpnet://id/p.png\n", "", s, sk);
	CHECK_EQ(s.entries.size(), size_t(1));
	CHECK_EQ(sk, 4);

	// limits
	std::string big;
	for (int i = 0; i < 2005; i++) big += "/m/" + std::to_string(i) + ".mp4\n";
	Playlist capd;
	parseM3u(big, "", capd, sk);
	CHECK_EQ(capd.entries.size(), PL_MAX_ENTRIES);
	CHECK_EQ(sk, 5);
	CHECK_EQ(parseM3u(std::string(PL_MAX_FILE_BYTES + 1, '#'), "", capd, sk), false);
	Playlist longl;
	parseM3u("/" + std::string(5000, 'x') + ".mp4\n/m/a.mp4\n", "", longl, sk);
	CHECK_EQ(longl.entries.size(), size_t(1));
	CHECK_EQ(sk, 1);

	// a playlist in a folder of the card (a Jellyfin export): its relative paths are its own folder's, and both
	// extensions are playlists and drop from the id
	Playlist jf;
	parseM3u("#EXTM3U\n#EXTINF:-1,Ace - Five\nAce/Five-A-Side/How Long.mp3\n/m/abs.mp3\n", "/music/Pop", jf, sk);
	CHECK_EQ(jf.entries.size(), size_t(2));
	CHECK_EQ(jf.entries[0].path, std::string("/music/Pop/Ace/Five-A-Side/How Long.mp3"));
	CHECK_EQ(jf.entries[0].title, std::string("Ace - Five"));
	CHECK_EQ(jf.entries[1].path, std::string("/m/abs.mp3"));
	CHECK_EQ(isPlaylistFile("/music/Pop/Hits.M3U8"), true);
	CHECK_EQ(isPlaylistFile("/music/Pop/Hits.m3u"), true);
	CHECK_EQ(isPlaylistFile("/music/Pop/Hits.mp3"), false);
	CHECK_EQ(isPlaylistFile("/music/.hidden.m3u8"), false);
	CHECK_EQ(playlistStem("/music/Pop/Hits.m3u8"), std::string("Hits"));
	CHECK_EQ(playlistStem("/state/playlists/.liked.m3u"), std::string(".liked"));
	CHECK_EQ(playlistStem("/state/playlists/plain"), std::string("plain"));

	// file names
	CHECK_EQ(playlistFileName("Road trip"), std::string("Road trip.m3u"));
	CHECK_EQ(playlistFileName("a/b"), std::string("a_b.m3u"));
	CHECK_EQ(playlistFileName("..x"), std::string("x.m3u"));
	CHECK_EQ(playlistFileName("x. ."), std::string("x.m3u"));
	CHECK_EQ(playlistFileName("a:b*c?\"d<e>f|g\\h"), std::string("a_b_c__d_e_f_g_h.m3u"));
	CHECK_EQ(playlistFileName(""), std::string("Playlist.m3u"));
	CHECK_EQ(playlistFileName(" ... "), std::string("Playlist.m3u"));
	std::string u8;
	for (int i = 0; i < 30; i++) u8 += "\xC3\xA9";	// 60 bytes
	CHECK_EQ(playlistFileName(u8 + "\xC3\xA9"), u8 + ".m3u");
	CHECK_EQ(playlistFileName("a" + u8), "a" + u8.substr(0, 58) + ".m3u");	// cut before a half character

	// name checks
	std::vector<std::string> have = {"Road trip", "Gym"};
	CHECK_EQ(checkPlaylistName("", have) == PlNameError::Empty, true);
	CHECK_EQ(checkPlaylistName("  ", have) == PlNameError::Empty, true);
	CHECK_EQ(checkPlaylistName(std::string(41, 'a'), have) == PlNameError::TooLong, true);
	CHECK_EQ(checkPlaylistName(std::string(40, 'a'), have) == PlNameError::None, true);
	CHECK_EQ(checkPlaylistName("a/b", have) == PlNameError::BadChar, true);
	CHECK_EQ(checkPlaylistName("a\tb", have) == PlNameError::BadChar, true);
	CHECK_EQ(checkPlaylistName("road TRIP", have) == PlNameError::Taken, true);
	CHECK_EQ(checkPlaylistName("road TRIP", have, "Road trip") == PlNameError::None, true);
	CHECK_EQ(checkPlaylistName("Gym", have, "Road trip") == PlNameError::Taken, true);
	CHECK_EQ(checkPlaylistName("Road trip", have, "Road trip") == PlNameError::None, true);

	// moves
	auto v = plv("abcdef");
	auto rm = moveSelection(v, {0, 1}, -1);	// a block at the top stays
	CHECK_EQ(plj(v), std::string("abcdef"));
	CHECK_EQ(plr(rm), std::string("0,1,2,3,4,5,"));
	v = plv("abcdef");
	rm = moveSelection(v, {0, 3}, -1);	// split: the top one stays, the other moves
	CHECK_EQ(plj(v), std::string("abdcef"));
	CHECK_EQ(plr(rm), std::string("0,1,3,2,4,5,"));
	v = plv("abcdef");
	rm = moveSelection(v, {1, 2, 4}, -1);
	CHECK_EQ(plj(v), std::string("bcaedf"));
	v = plv("abcdef");
	rm = moveSelection(v, {1, 2, 4}, 1);
	CHECK_EQ(plj(v), std::string("adbcfe"));
	CHECK_EQ(plr(rm), std::string("0,2,3,1,5,4,"));
	CHECK_EQ(remapSelection({1, 2, 4}, rm) == std::set<int>({2, 3, 5}), true);
	v = plv("abcdef");
	moveSelection(v, {4, 5}, 1);
	CHECK_EQ(plj(v), std::string("abcdef"));

	// gather
	v = plv("abcdef");
	rm = gatherSelection(v, {1, 3, 5});
	CHECK_EQ(plj(v), std::string("abdfce"));
	CHECK_EQ(plr(rm), std::string("0,1,4,2,5,3,"));
	v = plv("abcdef");
	gatherSelection(v, {4, 0});
	CHECK_EQ(plj(v), std::string("aebcdf"));

	// remove + remapIndex
	v = plv("abcdef");
	rm = removeEntries(v, {1, 2, 5});
	CHECK_EQ(plj(v), std::string("ade"));
	CHECK_EQ(plr(rm), std::string("0,-1,-1,1,2,-1,"));
	CHECK_EQ(remapIndex(3, rm), 1);
	CHECK_EQ(remapIndex(1, rm), 1);	// the next survivor
	CHECK_EQ(remapIndex(5, rm), 2);	// none after: the last
	CHECK_EQ(remapIndex(0, rm), 0);
	CHECK_EQ(remapIndex(0, std::vector<int>{-1, -1}), -1);

	// add, cap and dropped
	v = plv("abc");
	int dropped = 0;
	rm = addEntries(v, plv("xy"), 1, 100, dropped);
	CHECK_EQ(plj(v), std::string("axybc"));
	CHECK_EQ(plr(rm), std::string("0,3,4,"));
	CHECK_EQ(dropped, 0);
	rm = addEntries(v, plv("123"), -1, 7, dropped);
	CHECK_EQ(plj(v), std::string("axybc12"));
	CHECK_EQ(dropped, 1);
	rm = addEntries(v, plv("9"), -1, 7, dropped);
	CHECK_EQ(plj(v), std::string("axybc12"));
	CHECK_EQ(dropped, 1);

	// duplicates
	v = plv("abacbd");
	int removed = 0;
	rm = removeDuplicates(v, removed);
	CHECK_EQ(plj(v), std::string("abcd"));
	CHECK_EQ(removed, 2);
	CHECK_EQ(plr(rm), std::string("0,1,-1,2,-1,3,"));
	rm = removeDuplicates(v, removed);
	CHECK_EQ(removed, 0);

	// shuffle: a permutation, `first` first, the same for a seed
	for (uint64_t seed : {1ull, 2ull, 99ull})
	{
		auto sh = shuffleOrder(20, 7, seed);
		CHECK_EQ(sh.size(), size_t(20));
		CHECK_EQ(sh[0], 7);
		std::set<int> uniq(sh.begin(), sh.end());
		CHECK_EQ(uniq.size(), size_t(20));
		CHECK_EQ(*uniq.begin(), 0);
		CHECK_EQ(*uniq.rbegin(), 19);
		CHECK_EQ(shuffleOrder(20, 7, seed) == sh, true);
	}
	CHECK_EQ(shuffleOrder(20, 7, 1) == shuffleOrder(20, 7, 2), false);
	CHECK_EQ(shuffleOrder(1, 0, 5).size(), size_t(1));
	CHECK_EQ(shuffleOrder(0, 0, 5).size(), size_t(0));
	CHECK_EQ(shuffleOrder(5, -1, 5).size(), size_t(5));

	// folder entries
	int photos = 0;
	auto fe = folderEntries("/sd/Movies", {"10.mp4", ".hidden.mp4", "2.mp4", "a.jpg", "b.PNG", "n.txt", "song.mp3", "sub"}, photos);
	CHECK_EQ(photos, 2);
	CHECK_EQ(fe.size(), size_t(3));
	CHECK_EQ(fe[0].path, std::string("/sd/Movies/2.mp4"));
	CHECK_EQ(fe[1].path, std::string("/sd/Movies/10.mp4"));
	CHECK_EQ(fe[2].title, std::string("song"));
	auto fn = folderEntries(makeNetPath("ab12cd34", "/Media"), {"x.mkv"}, photos);
	CHECK_EQ(fn[0].path, netJoin(makeNetPath("ab12cd34", "/Media"), "x.mkv"));
	CHECK_EQ(entryTitle("/a/b/My Film.v2.mkv"), std::string("My Film.v2"));
	CHECK_EQ(entryTitle(fn[0].path), std::string("x"));

	// the store, on a temp dir
	char tmpl[] = "/tmp/bp-plstore-XXXXXX";
	std::string root = mkdtemp(tmpl);
	std::string dir = root + "/playlists";
	{
		PlaylistStore st(dir);
		CHECK_EQ(st.list().size(), size_t(1));	// Liked, always
		int ser = st.serial();
		std::string f1, f2, f3, fx;
		CHECK_EQ(st.create("beta 10", f1) == PlNameError::None, true);
		CHECK_EQ(st.create("Beta 2", f2) == PlNameError::None, true);
		CHECK_EQ(st.create("BETA 2", fx) == PlNameError::Taken, true);
		CHECK_EQ(st.create("beta/2", fx) == PlNameError::BadChar, true);
		CHECK_EQ(st.create("a:b", f3) == PlNameError::None, true);
		std::string f4;
		CHECK_EQ(st.create("a_b", f4) == PlNameError::None, true);	// same file name as "a:b": " (2)"
		CHECK_EQ(f4 != f3, true);
		CHECK_EQ(st.serial() > ser, true);
		auto li = st.list();
		CHECK_EQ(li.size(), size_t(5));
		CHECK_EQ(li[0].builtin, true);
		CHECK_EQ(li[1].name, std::string("a:b"));
		CHECK_EQ(li[2].name, std::string("a_b"));
		CHECK_EQ(li[3].name, std::string("Beta 2"));	// natural order: 2 before 10
		CHECK_EQ(li[4].name, std::string("beta 10"));
		CHECK_EQ(li[1].count, 0);

		Playlist pl;
		int skp;
		CHECK_EQ(st.load(f2, pl, skp), true);
		pl.entries = plv("abc");
		CHECK_EQ(st.save(pl), true);
		CHECK_EQ(st.list()[3].count, 3);
		Playlist back;
		CHECK_EQ(st.load(f2, back, skp), true);
		CHECK_EQ(back.entries.size(), size_t(3));
		CHECK_EQ(back.name, std::string("Beta 2"));

		std::string nf;
		CHECK_EQ(st.rename(f2, "beta 10", nf) == PlNameError::Taken, true);
		CHECK_EQ(st.rename(f2, "BETA 2", nf) == PlNameError::None, true);	// itself, new case
		CHECK_EQ(st.rename(nf, "Gamma", nf) == PlNameError::None, true);
		CHECK_EQ(access(f2.c_str(), F_OK) != 0, true);	// the old file is gone
		CHECK_EQ(access(nf.c_str(), F_OK) == 0, true);
		CHECK_EQ(nf, dir + "/Gamma.m3u");
		CHECK_EQ(st.load(nf, back, skp), true);
		CHECK_EQ(back.entries.size(), size_t(3));
		CHECK_EQ(back.name, std::string("Gamma"));
		CHECK_EQ(st.list().size(), size_t(5));

		// a stray .m3u8 and a non-playlist
		writeFileAtomic(dir + "/Extra.m3u8", "#EXTM3U\n/m/a.mp4\n");
		writeFileAtomic(dir + "/notes.txt", "x");
		auto l2 = st.list();
		CHECK_EQ(l2.size(), size_t(6));
		bool seen = false;
		for (const auto& i : l2)
			if (i.name == "Extra" && i.count == 1) seen = true;
		CHECK_EQ(seen, true);

		int ser2 = st.serial();
		CHECK_EQ(st.remove(nf), true);
		CHECK_EQ(st.serial() > ser2, true);
		CHECK_EQ(st.list().size(), size_t(5));
		CHECK_EQ(st.remove(nf), false);
		testLiked(st, dir);
	}
	{
		std::string cmd = "rm -rf '" + root + "'";
		if (system(cmd.c_str()) != 0) fprintf(stderr, "could not remove %s\n", root.c_str());
	}

	// 1000 lines, timed
	Playlist bigp;
	bigp.name = "Big";
	for (int i = 0; i < 1000; i++)
		bigp.entries.push_back({"/media/cards/Movies/Some Folder/File number " + std::to_string(i) + ".mkv", "File number " + std::to_string(i), 120.0 + i});
	auto t0 = std::chrono::steady_clock::now();
	std::string text = serializeM3u(bigp);
	Playlist bp2;
	parseM3u(text, "/x", bp2, sk);
	double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	CHECK_EQ(bp2.entries.size(), size_t(1000));
	CHECK_EQ(ms < 50, true);
	printf("playlists: parse+serialize of 1000 entries took %.2f ms\n", ms);
}


// the dashboard's Copy and Move between cards (treecopy): measured, copied out of sight, put in place last; a cancel or
// a clash leaves nothing behind, a link is refused before anything is written
static void testTreeCopy()
{
	char tmpl[] = "/tmp/bp-treecopy-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string T = made;
	auto slurp = [](const std::string& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); };
	auto exists = [](const std::string& p) { struct stat st; return lstat(p.c_str(), &st) == 0; };
	// nothing but `want` in a folder (no ".bp-copy-…" left over)
	auto names = [](const std::string& dir) {
		std::set<std::string> s;
		if (DIR* d = opendir(dir.c_str())) { while (dirent* e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) s.insert(e->d_name); closedir(d); }
		return s;
	};
	std::string big(3 * 1024 * 1024 + 17, '\0');
	for (size_t i = 0; i < big.size(); i++) big[i] = char((i * 7919) & 0xff);
	mkdir((T + "/src").c_str(), 0755);
	mkdir((T + "/src/Album").c_str(), 0755);
	mkdir((T + "/src/Album/.thumbs").c_str(), 0755);
	mkdir((T + "/dst").c_str(), 0755);
	std::ofstream(T + "/src/Album/a.mp3", std::ios::binary) << "song";
	std::ofstream(T + "/src/Album/big.mkv", std::ios::binary) << big;
	std::ofstream(T + "/src/Album/.thumbs/t", std::ios::binary) << "xy";
	struct timeval tv[2] = {{1000000000, 0}, {1000000000, 0}};
	utimes((T + "/src/Album/a.mp3").c_str(), tv);

	TreeInfo info;
	CHECK_EQ(scanTree(T + "/src/Album", info), true);
	CHECK_EQ(info.files, (uint64_t)3);
	CHECK_EQ(info.bytes, (uint64_t)(4 + big.size() + 2));
	CHECK_EQ(info.biggest, (uint64_t)big.size());
	// a folder the caller turns down (the dashboard's deny list)
	CHECK_EQ(scanTree(T + "/src/Album", info, [](const std::string& p) { return p.find(".thumbs") != std::string::npos; }), false);
	CHECK_EQ(info.bad, std::string(".thumbs"));

	// the whole folder, progress adding up to its size, dates kept
	uint64_t seen = 0;
	CHECK_EQ(copyTree(T + "/src/Album", T + "/dst/Album", [&](uint64_t add, const std::string&) { seen += add; return true; }), 0);
	CHECK_EQ(seen, (uint64_t)(4 + big.size() + 2));
	CHECK_EQ(slurp(T + "/dst/Album/big.mkv") == big, true);
	CHECK_EQ(slurp(T + "/dst/Album/a.mp3"), std::string("song"));
	CHECK_EQ(slurp(T + "/dst/Album/.thumbs/t"), std::string("xy"));
	struct stat st;
	CHECK_EQ(stat((T + "/dst/Album/a.mp3").c_str(), &st) == 0 && st.st_mtime == 1000000000, true);
	CHECK_EQ(names(T + "/dst"), (std::set<std::string>{"Album"}));
	CHECK_EQ(exists(T + "/src/Album/a.mp3"), true);	// a copy leaves the original

	// never replaced: the name is taken
	CHECK_EQ(copyTree(T + "/src/Album", T + "/dst/Album"), EEXIST);
	CHECK_EQ(copyTree(T + "/src/Album/a.mp3", T + "/dst/Album/a.mp3"), EEXIST);
	CHECK_EQ(slurp(T + "/dst/Album/a.mp3"), std::string("song"));

	// cancelled mid-file: nothing of it stays
	int calls = 0;
	CHECK_EQ(copyTree(T + "/src/Album", T + "/dst/Album2", [&](uint64_t, const std::string&) { return ++calls < 2; }), ECANCELED);
	CHECK_EQ(exists(T + "/dst/Album2"), false);
	CHECK_EQ(names(T + "/dst"), (std::set<std::string>{"Album"}));

	// one file, to a new name
	CHECK_EQ(copyTree(T + "/src/Album/big.mkv", T + "/dst/one.mkv"), 0);
	CHECK_EQ(slurp(T + "/dst/one.mkv") == big, true);
	CHECK_EQ(names(T + "/dst"), (std::set<std::string>{"Album", "one.mkv"}));

	// a link in a folder: refused before anything is written
	symlink("/etc", (T + "/src/Album/ln").c_str());
	CHECK_EQ(scanTree(T + "/src/Album", info), false);
	CHECK_EQ(info.bad, std::string("ln"));
	// copyTree itself fails on one too, and cleans up
	CHECK_EQ(copyTree(T + "/src/Album", T + "/dst/Album3"), EINVAL);
	CHECK_EQ(exists(T + "/dst/Album3"), false);
	CHECK_EQ(names(T + "/dst"), (std::set<std::string>{"Album", "one.mkv"}));
	// a missing source
	CHECK_EQ(scanTree(T + "/src/none", info), false);
	CHECK_EQ(copyTree(T + "/src/none", T + "/dst/none"), ENOENT);

	// the rename that never replaces
	std::ofstream(T + "/dst/x", std::ios::binary) << "x";
	CHECK_EQ(renameNoReplace(T + "/dst/x", T + "/dst/one.mkv"), EEXIST);
	CHECK_EQ(renameNoReplace(T + "/dst/x", T + "/dst/y"), 0);
	CHECK_EQ(slurp(T + "/dst/y"), std::string("x"));

	// removeTree takes links away without following them
	removeTree(T + "/src");
	CHECK_EQ(exists(T + "/src"), false);
	CHECK_EQ(exists("/etc"), true);
	removeTree(T);
	CHECK_EQ(exists(T), false);
}

static void testWeb()
{
	// PIN alphabet, uniformity, injected rng
	CHECK_EQ(std::string(WEB_PIN_ALPHABET), std::string("34679ACDEFHJKMNPRTWXY"));
	CHECK_EQ(strlen(WEB_PIN_ALPHABET), size_t(21));
	{
		uint32_t n = 0;
		CHECK_EQ(makePin([&] { return n++; }), std::string("3467"));
		CHECK_EQ(makePin([&] { return uint32_t(20); }), std::string("YYYY"));
		// values at or past the largest multiple of 21 are skipped, not folded onto the first characters
		const uint32_t limit = uint32_t(0x100000000ull - (0x100000000ull % 21));
		std::vector<uint32_t> seq = {0xFFFFFFFFu, limit, limit - 1, 0, 1, 2};
		size_t k = 0;
		CHECK_EQ(makePin([&] { return seq[k++]; }), std::string("Y346"));
		std::map<char, int> hist;
		uint64_t x = 88172645463325252ull;
		auto xr = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return uint32_t(x >> 16); };
		for (int i = 0; i < 21000; i++)
			for (char c : makePin(xr)) hist[c]++;
		CHECK_EQ(hist.size(), size_t(21));
		for (auto& kv : hist) CHECK_EQ(kv.second > 3600 && kv.second < 4400, true);	// 4000 each
		for (int i = 0; i < 50; i++) CHECK_EQ(validPin(makePin()), true);
	}
	CHECK_EQ(validPin("34AY"), true);
	CHECK_EQ(validPin("34ay"), true);
	CHECK_EQ(validPin("34A"), false);
	CHECK_EQ(validPin("34AY3"), false);
	CHECK_EQ(validPin("0OIL"), false);
	CHECK_EQ(validPin("34A5"), false);
	CHECK_EQ(validPin(""), false);
	CHECK_EQ(validPin(std::string("34A\0", 4)), false);
	CHECK_EQ(pinMatches("34ay", "34AY"), true);
	CHECK_EQ(pinMatches("34AY", "34ay"), true);
	CHECK_EQ(pinMatches("34AX", "34AY"), false);
	CHECK_EQ(pinMatches("34A", "34AY"), false);
	CHECK_EQ(pinMatches("34AYY", "34AY"), false);
	CHECK_EQ(pinMatches("", "34AY"), false);
	CHECK_EQ(pinMatches("", ""), true);

	// PinGate
	{
		PinGate g;
		int64_t t = 1000000;
		PinResult r = g.attempt("1.1.1.1", true, t);
		CHECK_EQ(r.ok, true);
		CHECK_EQ(r.left, 5);
		for (int i = 1; i <= 4; i++)
		{
			r = g.attempt("1.1.1.1", false, t += 1000);
			CHECK_EQ(r.ok, false);
			CHECK_EQ(r.left, 5 - i);
			CHECK_EQ(r.retryAfterS, 0);
		}
		r = g.attempt("1.1.1.1", false, t += 1000);	// the 5th
		int64_t lockT = t;
		CHECK_EQ(r.left, 0);
		CHECK_EQ(r.retryAfterS, 60);
		CHECK_EQ(g.lockedFor("1.1.1.1", t), 60);
		CHECK_EQ(g.lockedFor("1.1.1.1", t + 59001), 1);
		CHECK_EQ(g.lockedFor("1.1.1.1", t + 60000), 0);
		CHECK_EQ(g.lockedFor("2.2.2.2", t), 0);
		// locked: the right PIN is refused too, and nothing is counted
		r = g.attempt("1.1.1.1", true, t + 10000);
		CHECK_EQ(r.ok, false);
		CHECK_EQ(r.retryAfterS, 50);
		// another address is untouched
		r = g.attempt("2.2.2.2", false, t);
		CHECK_EQ(r.left, 4);
		// after it: 5 more, and the next lockout doubles
		t = lockT + 60000;
		for (int i = 0; i < 4; i++) g.attempt("1.1.1.1", false, t += 100);
		r = g.attempt("1.1.1.1", false, t += 100);
		CHECK_EQ(r.retryAfterS, 120);
		t += 120000;
		for (int i = 0; i < 4; i++) g.attempt("1.1.1.1", false, t += 100);
		CHECK_EQ(g.attempt("1.1.1.1", false, t += 100).retryAfterS, 240);
		// up to 15 minutes
		int last = 0;
		for (int round = 0; round < 6; round++)
		{
			t += 16 * 60 * 1000;
			for (int i = 0; i < 5; i++) last = g.attempt("1.1.1.1", false, t += 100).retryAfterS;
		}
		CHECK_EQ(last, 900);
		// a success resets that address
		t += 16 * 60 * 1000;
		g.attempt("1.1.1.1", false, t);
		CHECK_EQ(g.attempt("1.1.1.1", true, t + 1).ok, true);
		for (int i = 0; i < 4; i++) g.attempt("1.1.1.1", false, t += 100);
		CHECK_EQ(g.attempt("1.1.1.1", false, t += 100).retryAfterS, 60);
		// reset() forgets the lockouts
		g.reset();
		CHECK_EQ(g.lockedFor("1.1.1.1", t), 0);
		CHECK_EQ(g.attempt("1.1.1.1", false, t).left, 4);
	}
	{
		// 30 failures from many addresses within 10 minutes: rotate once
		PinGate g;
		int64_t t = 0;
		int rotates = 0, at = -1;
		for (int i = 0; i < 29; i++)
		{
			PinResult r = g.attempt("10.0.0." + std::to_string(i), false, t += 1000);
			if (r.rotate) { rotates++; at = i; }
		}
		CHECK_EQ(rotates, 0);
		PinResult r = g.attempt("10.0.1.1", false, t += 1000);
		CHECK_EQ(r.rotate, true);
		CHECK_EQ(at, -1);
		// the window starts again
		for (int i = 0; i < 29; i++) CHECK_EQ(g.attempt("10.0.2." + std::to_string(i), false, t += 1000).rotate, false);
		CHECK_EQ(g.attempt("10.0.3.1", false, t += 1000).rotate, true);
		// spread over more than 10 minutes: no rotation
		PinGate h;
		t = 0;
		bool any = false;
		for (int i = 0; i < 100; i++) any = h.attempt("10.1.0." + std::to_string(i), false, t += 30000).rotate || any;
		CHECK_EQ(any, false);
		// one address that locks out doesn't count attempts it's refused
		PinGate k;
		t = 0;
		for (int i = 0; i < 100; i++) any = k.attempt("9.9.9.9", false, t += 10).rotate || any;
		CHECK_EQ(any, false);
	}

	// tokens, sessions
	{
		uint32_t n = 0;
		std::string tk = newToken([&] { return n++; });
		CHECK_EQ(tk.size(), size_t(64));
		CHECK_EQ(tk.substr(0, 16), std::string("0000000001000000"));
		std::string t1 = newToken(), t2 = newToken();
		CHECK_EQ(t1.size(), size_t(64));
		CHECK_EQ(t1 != t2, true);
		CHECK_EQ(t1.find_first_not_of("0123456789abcdef"), std::string::npos);
		CHECK_EQ(hashToken("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
		CHECK_EQ(hashToken(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

		SessionStore s;
		std::string h1 = hashToken("one"), h2 = hashToken("two");
		s.add(h1, 1000 + WEB_SESSION_S);
		s.add(h2, 500);
		CHECK_EQ(s.size(), size_t(2));
		bool renew = true;
		CHECK_EQ(s.check(h1, 1000, renew), true);
		CHECK_EQ(renew, false);
		CHECK_EQ(s.check(h1, 1000 + WEB_SESSION_S / 2 + 1, renew), true);
		CHECK_EQ(renew, true);
		CHECK_EQ(s.check(h1, 1000 + WEB_SESSION_S, renew), false);	// expired exactly now
		CHECK_EQ(s.check(h2, 500, renew), false);
		CHECK_EQ(s.check(h2, 499, renew), true);
		CHECK_EQ(s.check("nope", 0, renew), false);
		CHECK_EQ(renew, false);
		s.renew(h2, 9000);
		CHECK_EQ(s.check(h2, 8000, renew), true);
		s.renew("unknown", 9000);
		CHECK_EQ(s.size(), size_t(2));
		std::string text = s.serialize();
		SessionStore s2;
		s2.add(hashToken("stale"), 1);
		s2.parse(text);
		CHECK_EQ(s2.size(), size_t(2));
		CHECK_EQ(s2.serialize(), text);
		CHECK_EQ(s2.check(h1, 1000, renew), true);
		s2.parse("garbage\n" + h1 + "\t12x\n" + h1 + "\t77\nshort\t5\n\n" + h2 + "\n");
		CHECK_EQ(s2.size(), size_t(1));
		CHECK_EQ(s2.serialize(), h1 + "\t77\n");
		s2.remove(h1);
		CHECK_EQ(s2.size(), size_t(0));
		s.clear();
		CHECK_EQ(s.size(), size_t(0));
		CHECK_EQ(s.serialize(), std::string());
	}

	// cookies
	CHECK_EQ(cookieValue("bp_s=abc", "bp_s"), std::string("abc"));
	CHECK_EQ(cookieValue("a=1; bp_s=abc; b=2", "bp_s"), std::string("abc"));
	CHECK_EQ(cookieValue("a=1;bp_s=abc;b=2", "bp_s"), std::string("abc"));
	CHECK_EQ(cookieValue("a=1;   bp_s=abc  ", "bp_s"), std::string("abc"));
	CHECK_EQ(cookieValue("xbp_s=zzz; bp_s=abc", "bp_s"), std::string("abc"));
	CHECK_EQ(cookieValue("bp_s2=zzz", "bp_s"), std::string(""));
	CHECK_EQ(cookieValue("bp_s=", "bp_s"), std::string(""));
	CHECK_EQ(cookieValue("bp_s", "bp_s"), std::string(""));
	CHECK_EQ(cookieValue("", "bp_s"), std::string(""));
	CHECK_EQ(cookieValue("a=1; b=2", "bp_s"), std::string(""));
	CHECK_EQ(cookieValue("bp_s=first; bp_s=second", "bp_s"), std::string("first"));
	CHECK_EQ(cookieValue("a=b=c", "a"), std::string("b=c"));

	// resolveVirtual on a real tree
	{
		char tpl[] = "/tmp/bp-web-XXXXXX";
		char* made = mkdtemp(tpl);
		CHECK_EQ(made != nullptr, true);
		std::string base = made ? made : "/tmp/bp-web-none";
		auto sh = [](const std::string& c) { return system(c.c_str()); };
		sh("mkdir -p '" + base + "/card/Music/sub' '" + base + "/card2' '" + base + "/outside' '" + base + "/card/state' '" +
			base + "/card/.hidden' '" + base + "/cardx'");
		sh("echo a > '" + base + "/card/Music/a.mp3'; echo s > '" + base + "/outside/secret.mp3'; echo x > '" + base +
			"/card/state/web.conf'; echo h > '" + base + "/card/.hidden/h.mp3'; echo b > '" + base + "/cardx/b.mp3'");
		sh("ln -s '" + base + "/outside' '" + base + "/card/Music/escape'; ln -s '" + base + "/card/Music/a.mp3' '" + base +
			"/card/Music/inlink.mp3'; ln -s '" + base + "/outside/secret.mp3' '" + base + "/card/Music/leak.mp3'; ln -s '" +
			base + "/nowhere' '" + base + "/card/Music/dangling'; ln -s '" + base + "/cardx' '" + base + "/card/sib'");
		std::string card, card2;
		{
			char b[PATH_MAX];
			card = realpath((base + "/card").c_str(), b) ? b : "";
			card2 = realpath((base + "/card2").c_str(), b) ? b : "";
		}
		std::vector<WebRoot> roots = {{"This card", base + "/card"}, {"Second", base + "/card2"}};
		std::vector<std::string> deny = {base + "/card/state", "/data/home"};
		std::string real;
		auto ok = [&](const std::string& v, bool create = false) { real.clear(); return resolveVirtual(roots, deny, v, real, create); };

		CHECK_EQ(ok("0"), true);
		CHECK_EQ(real, card);
		CHECK_EQ(ok("0/"), true);
		CHECK_EQ(real, card);
		CHECK_EQ(ok("1"), true);
		CHECK_EQ(real, card2);
		CHECK_EQ(ok("0/Music"), true);
		CHECK_EQ(real, card + "/Music");
		CHECK_EQ(ok("0/Music/"), true);
		CHECK_EQ(real, card + "/Music");
		CHECK_EQ(ok("0/Music/a.mp3"), true);
		CHECK_EQ(real, card + "/Music/a.mp3");
		CHECK_EQ(ok("0/Music/inlink.mp3"), true);	// a link that stays inside is fine
		CHECK_EQ(real, card + "/Music/a.mp3");
		// refusals
		for (const char* bad : {"", "/", "/0", "0//Music", "0/Music//a.mp3", "0/../outside", "0/Music/../../outside",
			"0/..", "0/.", "0/./Music", "0/.hidden", "0/.hidden/h.mp3", "0/Music/.x", "2", "2/", "99/Music", "-1", "x/Music",
			"+0", " 0", "0 ", "00000000000/x", "0/missing", "0/Music/escape", "0/Music/escape/secret.mp3", "0/Music/leak.mp3",
			"0/Music/dangling", "0/sib", "0/sib/b.mp3", "0/state", "0/state/web.conf", "0/state/"})
		{
			CHECK_EQ(ok(bad), false);
			if (ok(bad)) fprintf(stderr, "  accepted: %s\n", bad);
		}
		CHECK_EQ(ok(std::string("0/Music/a.mp3\0x", 15)), false);
		CHECK_EQ(ok(std::string("0/Mu\0sic", 8)), false);
		real = "unchanged";
		CHECK_EQ(resolveVirtual(roots, deny, "0/..", real, false), false);
		CHECK_EQ(real, std::string("unchanged"));
		// a root whose name is a prefix of a sibling (card vs cardx) doesn't leak through "card/../cardx"
		CHECK_EQ(ok("0/../cardx/b.mp3"), false);
		// deny matches the real path: a link into the state folder is refused too
		sh("ln -s '" + base + "/card/state' '" + base + "/card/Music/tolink'");
		CHECK_EQ(ok("0/Music/tolink/web.conf"), false);
		CHECK_EQ(ok("0/Music/tolink"), false);
		// deny with a trailing slash, and one that doesn't exist yet
		CHECK_EQ(resolveVirtual(roots, {base + "/card/Music/"}, "0/Music/a.mp3", real, false), false);
		CHECK_EQ(resolveVirtual(roots, {base + "/card/Mus"}, "0/Music/a.mp3", real, false), true);	// "/Mus" isn't "/Music"
		CHECK_EQ(resolveVirtual(roots, {base + "/card/Later"}, "0/Later", real, true), false);	// not made, and under deny
		// a root that is missing refuses
		CHECK_EQ(resolveVirtual({{"gone", base + "/missing"}}, deny, "0", real, false), false);
		CHECK_EQ(resolveVirtual({}, deny, "0", real, false), false);

		// forCreate
		CHECK_EQ(ok("0/Music/new.mp3", true), true);
		CHECK_EQ(real, card + "/Music/new.mp3");
		CHECK_EQ(ok("0/Music/a.mp3", true), true);	// existing is fine: the caller checks the clash
		CHECK_EQ(real, card + "/Music/a.mp3");
		CHECK_EQ(ok("0/Top.srt", true), true);
		CHECK_EQ(real, card + "/Top.srt");
		CHECK_EQ(ok("0/Music/new folder/", true), true);
		CHECK_EQ(real, card + "/Music/new folder");
		CHECK_EQ(ok("0/Music/inlink.mp3", true), true);	// a link inside stays
		for (const char* bad : {"0", "0/", "0/Music/sub/x/y.mp3", "0/nope/x.mp3", "0/Music/.new", "0/Music/a:b.mp3",
			"0/Music/a?.mp3", "0/Music/ ", "0/Music/escape/new.mp3", "0/Music/leak.mp3", "0/Music/dangling", "0/Music/../x.mp3",
			"0/Music//x.mp3", "0/state/new.mp3", "0/Music/a\\b", "2/x.mp3", "0/.hidden/new.mp3", "0/sib/new.mp3"})
		{
			CHECK_EQ(ok(bad, true), false);
			if (ok(bad, true)) fprintf(stderr, "  create accepted: %s\n", bad);
		}
		CHECK_EQ(ok(std::string("0/Music/a\0.mp3", 14), true), false);
		CHECK_EQ(ok(std::string(300, 'a').insert(0, "0/Music/"), true), false);	// too long a name

		// toVirtual
		CHECK_EQ(toVirtual(roots, card), std::string("0"));
		CHECK_EQ(toVirtual(roots, card + "/Music/a.mp3"), std::string("0/Music/a.mp3"));
		CHECK_EQ(toVirtual(roots, base + "/card/Music/a.mp3"), std::string("0/Music/a.mp3"));	// unresolved base too
		CHECK_EQ(toVirtual(roots, card2 + "/x/y.mp3"), std::string("1/x/y.mp3"));	// not there: still by name
		CHECK_EQ(toVirtual(roots, card + "/Music/escape/secret.mp3"), std::string(""));	// resolves outside
		CHECK_EQ(toVirtual(roots, base + "/cardx/b.mp3"), std::string(""));
		CHECK_EQ(toVirtual(roots, base), std::string(""));
		CHECK_EQ(toVirtual(roots, "/etc/passwd"), std::string(""));
		CHECK_EQ(toVirtual(roots, ""), std::string(""));
		CHECK_EQ(toVirtual({}, card), std::string(""));
		// the most specific root wins when one sits in another
		CHECK_EQ(toVirtual({{"a", base + "/card"}, {"b", base + "/card/Music"}}, card + "/Music/a.mp3"), std::string("1/a.mp3"));
		// servedVirtual (Recent): never the state folder, a hidden part or outside; a gone file still by name
		CHECK_EQ(servedVirtual(roots, deny, card + "/Music/a.mp3"), std::string("0/Music/a.mp3"));
		CHECK_EQ(servedVirtual(roots, deny, card + "/Music/gone.mp3"), std::string("0/Music/gone.mp3"));
		CHECK_EQ(servedVirtual(roots, deny, card + "/state/x.mp3"), std::string(""));
		CHECK_EQ(servedVirtual(roots, deny, card + "/.hidden/h.mp3"), std::string(""));
		CHECK_EQ(servedVirtual(roots, deny, card + "/Music/tolink/web.conf"), std::string(""));
		CHECK_EQ(servedVirtual(roots, deny, "/etc/passwd"), std::string(""));

		sh("rm -rf '" + base + "'");
	}

	// names
	CHECK_EQ(validName("a.mp3"), true);
	CHECK_EQ(validName("My Song (live) [2020] #1 & more, 'ok'.flac"), true);
	CHECK_EQ(validName("caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC.mp3"), true);
	CHECK_EQ(validName(std::string(255, 'a')), true);
	CHECK_EQ(validName(std::string(256, 'a')), false);
	CHECK_EQ(validName(std::string(86, '\xE6') ), true);	// 86 bytes, bytes not characters
	CHECK_EQ(validName(std::string(128, '\xC3') + std::string(128, 'a')), false);
	CHECK_EQ(validName(""), false);
	CHECK_EQ(validName(" "), false);
	CHECK_EQ(validName("   "), false);
	CHECK_EQ(validName("."), false);
	CHECK_EQ(validName(".."), false);
	CHECK_EQ(validName("..."), true);
	CHECK_EQ(validName(" a "), true);
	for (char c : std::string("/\\<>:\"|?*"))
	{
		CHECK_EQ(validName(std::string("a") + c + "b"), false);
		CHECK_EQ(validName(std::string(1, c)), false);
	}
	CHECK_EQ(validName("a\tb"), false);
	CHECK_EQ(validName("a\nb"), false);
	CHECK_EQ(validName(std::string("a\0b", 3)), false);
	CHECK_EQ(validName("a\x7f"), false);
	CHECK_EQ(validName("a\x1f"), false);
	// addresses
	for (const char* ip : {"127.0.0.1", "127.255.255.255", "10.0.0.1", "10.255.255.255", "172.16.0.1", "172.31.255.255",
		"192.168.0.1", "192.168.255.255", "169.254.1.1", "::1", "fe80::1", "fe80::abcd%wlan0", "febf::1", "fc00::1",
		"fd12:3456::1", "fdff::1", "::ffff:192.168.1.5", "::ffff:127.0.0.1", "::ffff:10.1.1.1"})
	{
		CHECK_EQ(privateAddress(ip), true);
		if (!privateAddress(ip)) fprintf(stderr, "  not private: %s\n", ip);
	}
	for (const char* ip : {"8.8.8.8", "172.15.255.255", "172.32.0.1", "192.167.1.1", "192.169.1.1", "11.0.0.1", "169.253.1.1",
		"0.0.0.0", "100.64.0.1", "1.1.1.1", "2001:db8::1", "2606:4700::1111", "fec0::1", "fe00::1", "fb00::1", "fe::1",
		"::", "::2", "::ffff:8.8.8.8", "::ffff:172.32.0.1", "", "localhost", "evil.com", "192.168.1", "192.168.1.256",
		"192.168.1.1.1", "not an ip", "[::1]", "::1x", " 10.0.0.1"})
	{
		CHECK_EQ(privateAddress(ip), false);
		if (privateAddress(ip)) fprintf(stderr, "  private: %s\n", ip);
	}
	for (const char* h : {"192.168.1.5", "192.168.1.5:8080", "localhost", "localhost:8080", "LOCALHOST:80", "127.0.0.1:8081",
		"[::1]", "[::1]:8080", "[fe80::1]:80", "10.0.0.1:1", "8.8.8.8", "[2001:db8::1]:8080"})
	{
		CHECK_EQ(hostAllowed(h), true);
		if (!hostAllowed(h)) fprintf(stderr, "  host refused: %s\n", h);
	}
	for (const char* h : {"", "evil.com", "evil.com:8080", "192.168.1.5.evil.com", "localhost.evil.com", "localhost.", "foo.localhost",
		"banana.local", "192.168.1.5:", "192.168.1.5:abc", "192.168.1.5:123456", "192.168.1.5:80:80", "::1", "[::1", "[::1]8080",
		"[::1]:", "[::1]:x", "[192.168.1.5]", "[evil]", ":8080", "192.168.1", "192.168.1.256", "1.2.3", " 192.168.1.5",
		"192.168.1.5 ", "0x7f.0.0.1", "2130706433", "192.168.1.5/", "user@192.168.1.5", "[::1]:8080:1"})
	{
		CHECK_EQ(hostAllowed(h), false);
		if (hostAllowed(h)) fprintf(stderr, "  host allowed: %s\n", h);
	}
	CHECK_EQ(interfaceRank("wlan0"), 3);
	CHECK_EQ(interfaceRank("wlan1"), 3);
	CHECK_EQ(interfaceRank("eth0"), 2);
	CHECK_EQ(interfaceRank("enp3s0"), 2);
	CHECK_EQ(interfaceRank("en0"), 2);
	CHECK_EQ(interfaceRank("br0"), 1);
	CHECK_EQ(interfaceRank("tun0"), 1);
	CHECK_EQ(interfaceRank("wwan0"), 1);
	CHECK_EQ(interfaceRank("lo"), 0);
	CHECK_EQ(interfaceRank("usb0"), 0);
	CHECK_EQ(interfaceRank("docker0"), 0);
	CHECK_EQ(interfaceRank("veth1a2b"), 0);
	CHECK_EQ(interfaceRank(""), 1);

	// JSON
	{
		JsonWriter j;
		j.obj().key("a").num(1).key("b").str("x").key("c").arr().num(1.5).num(int64_t(-7)).boolean(true).null().end()
			.key("d").obj().end().key("e").arr().end().key("f").obj().key("g").boolean(false).end().end();
		CHECK_EQ(j.out(), std::string("{\"a\":1,\"b\":\"x\",\"c\":[1.5,-7,true,null],\"d\":{},\"e\":[],\"f\":{\"g\":false}}"));
		JsonWriter k;
		k.arr().obj().key("p").str("q").end().obj().end().arr().num(1).end().end();
		CHECK_EQ(k.out(), std::string("[{\"p\":\"q\"},{},[1]]"));
		JsonWriter r;
		r.obj().key("x").raw("{\"y\":[1,2]}").key("z").raw("").key("w").num(2).end();
		CHECK_EQ(r.out(), std::string("{\"x\":{\"y\":[1,2]},\"z\":null,\"w\":2}"));
		JsonWriter u;
		u.arr().num(size_t(5)).num(int(-1)).num(uint64_t(1) << 40).num(3.0f).num(0.1).num(1e20).num(-0.0).end();
		CHECK_EQ(u.out(), std::string("[5,-1,1099511627776,3,0.1,1e+20,-0]"));
		JsonWriter n;
		n.arr().num(std::nan("")).num(INFINITY).num(-INFINITY).end();
		CHECK_EQ(n.out(), std::string("[null,null,null]"));
		JsonWriter v;
		v.arr().num(123456789.123456789).num(1.0 / 3).end();
		CHECK_EQ(v.out(), std::string("[123456789.12345679,0.3333333333333333]"));
		JsonWriter e;
		CHECK_EQ(e.out(), std::string());
		e.str("x");
		CHECK_EQ(e.out(), std::string("\"x\""));
	}
	CHECK_EQ(JsonWriter::escape("a\"b\\c/d"), std::string("\"a\\\"b\\\\c/d\""));
	CHECK_EQ(JsonWriter::escape("\b\f\n\r\t"), std::string("\"\\b\\f\\n\\r\\t\""));
	CHECK_EQ(JsonWriter::escape(std::string("\x01\x1f\x00", 3)), std::string("\"\\u0001\\u001f\\u0000\""));
	CHECK_EQ(JsonWriter::escape("\x7f"), std::string("\"\x7f\""));
	CHECK_EQ(JsonWriter::escape("caf\xC3\xA9 \xE6\x97\xA5 \xF0\x9F\x8E\xB5"), std::string("\"caf\xC3\xA9 \xE6\x97\xA5 \xF0\x9F\x8E\xB5\""));
	const std::string FFFD = "\xEF\xBF\xBD";
	CHECK_EQ(JsonWriter::escape("a\xFF" "b"), "\"a" + FFFD + "b\"");
	CHECK_EQ(JsonWriter::escape("\x80"), "\"" + FFFD + "\"");
	CHECK_EQ(JsonWriter::escape("a\xC3"), "\"a" + FFFD + "\"");	// cut short
	CHECK_EQ(JsonWriter::escape("\xC3("), "\"" + FFFD + "(\"");
	CHECK_EQ(JsonWriter::escape("\xC0\xAF"), "\"" + FFFD + FFFD + "\"");	// overlong
	CHECK_EQ(JsonWriter::escape("\xE0\x80\x80"), "\"" + FFFD + FFFD + FFFD + "\"");
	CHECK_EQ(JsonWriter::escape("\xED\xA0\x80"), "\"" + FFFD + FFFD + FFFD + "\"");	// a surrogate
	CHECK_EQ(JsonWriter::escape("\xF4\x90\x80\x80"), "\"" + FFFD + FFFD + FFFD + FFFD + "\"");	// past U+10FFFF
	CHECK_EQ(JsonWriter::escape("\xF0\x9F\x8E"), "\"" + FFFD + FFFD + FFFD + "\"");
	CHECK_EQ(JsonWriter::escape("\xE2\x82\xAC\xE2\x82"), "\"\xE2\x82\xAC" + FFFD + FFFD + "\"");

	// playability
	CHECK_EQ(std::string(mimeFor("a.mp3")), std::string("audio/mpeg"));
	CHECK_EQ(std::string(mimeFor("A.MP3")), std::string("audio/mpeg"));
	CHECK_EQ(std::string(mimeFor("a.m4a")), std::string("audio/mp4"));
	CHECK_EQ(std::string(mimeFor("a.flac")), std::string("audio/flac"));
	CHECK_EQ(std::string(mimeFor("a.opus")), std::string("audio/ogg"));
	CHECK_EQ(std::string(mimeFor("a.wav")), std::string("audio/wav"));
	CHECK_EQ(std::string(mimeFor("a.mp4")), std::string("video/mp4"));
	CHECK_EQ(std::string(mimeFor("a.webm")), std::string("video/webm"));
	CHECK_EQ(std::string(mimeFor("a.mkv")), std::string("video/x-matroska"));
	CHECK_EQ(std::string(mimeFor("a.jpg")), std::string("image/jpeg"));
	CHECK_EQ(std::string(mimeFor("a.jpeg")), std::string("image/jpeg"));
	CHECK_EQ(std::string(mimeFor("a.png")), std::string("image/png"));
	CHECK_EQ(std::string(mimeFor("a.vtt")), std::string("text/vtt; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("index.html")), std::string("text/html; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("app.js")), std::string("text/javascript; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("style.css")), std::string("text/css; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("sprite.svg")), std::string("image/svg+xml"));
	CHECK_EQ(std::string(mimeFor("Inter.ttf")), std::string("font/ttf"));
	CHECK_EQ(std::string(mimeFor("x.woff2")), std::string("font/woff2"));
	CHECK_EQ(std::string(mimeFor("OFL.txt")), std::string("text/plain; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("a.json")), std::string("application/json; charset=utf-8"));
	CHECK_EQ(std::string(mimeFor("a.xyz")), std::string("application/octet-stream"));
	CHECK_EQ(std::string(mimeFor("noext")), std::string("application/octet-stream"));
	CHECK_EQ(std::string(mimeFor("")), std::string("application/octet-stream"));

	CHECK_EQ(playableByName("a.mp3") == Playable::Yes, true);
	CHECK_EQ(playableByName("a.M4A") == Playable::Yes, true);
	CHECK_EQ(playableByName("a.flac") == Playable::Yes, true);
	CHECK_EQ(playableByName("a.jpg") == Playable::Yes, true);
	CHECK_EQ(playableByName("a.mp4") == Playable::Maybe, true);
	CHECK_EQ(playableByName("a.mkv") == Playable::Maybe, true);
	CHECK_EQ(playableByName("a.webm") == Playable::Maybe, true);
	CHECK_EQ(playableByName("a.ape") == Playable::No, true);
	CHECK_EQ(playableByName("a.wma") == Playable::No, true);
	CHECK_EQ(playableByName("a.avi") == Playable::No, true);
	CHECK_EQ(playableByName("a.xyz") == Playable::No, true);
	CHECK_EQ(playableByName("noext") == Playable::No, true);

	const char* MP4 = "mov,mp4,m4a,3gp,3g2,mj2";
	const char* MKV = "matroska,webm";
	auto P = [](const char* c, const char* v, const char* a) { return playability(c, v, a); };
	// an ".mp3" that is MPEG layer II inside (as FFmpeg probes it: container mp3, audio mp2): no browser plays it
	CHECK_EQ(P("mp3", "", "mp2") == Playable::No, true);
	CHECK_EQ(P("mp3", "", "mp1") == Playable::No, true);
	CHECK_EQ(P("mp3", "", "mp3") == Playable::Yes, true);
	// yes
	CHECK_EQ(P("mp3", "", "mp3") == Playable::Yes, true);
	CHECK_EQ(P("mp3", "mjpeg", "mp3") == Playable::Maybe, true);	// cover art counts as a video stream: left to the browser
	CHECK_EQ(P("aac", "", "aac") == Playable::Yes, true);
	CHECK_EQ(P(MP4, "", "aac") == Playable::Yes, true);
	CHECK_EQ(P("flac", "", "flac") == Playable::Yes, true);
	CHECK_EQ(P("ogg", "", "vorbis") == Playable::Yes, true);
	CHECK_EQ(P("ogg", "", "opus") == Playable::Yes, true);
	CHECK_EQ(P("wav", "", "pcm_s16le") == Playable::Yes, true);
	CHECK_EQ(P("wav", "", "pcm_s24le") == Playable::Yes, true);
	CHECK_EQ(P(MP4, "h264", "aac") == Playable::Yes, true);
	CHECK_EQ(P(MP4, "h264", "") == Playable::Yes, true);
	CHECK_EQ(P(MP4, "vp9", "opus") == Playable::Yes, true);
	CHECK_EQ(P(MP4, "av1", "aac") == Playable::Yes, true);
	CHECK_EQ(P(MKV, "vp8", "vorbis") == Playable::Yes, true);
	CHECK_EQ(P(MKV, "vp9", "opus") == Playable::Yes, true);
	CHECK_EQ(P(MKV, "av1", "opus") == Playable::Yes, true);
	CHECK_EQ(P("MOV,MP4", "H264", "AAC") == Playable::Yes, true);
	// maybe
	CHECK_EQ(P(MP4, "hevc", "aac") == Playable::Maybe, true);
	CHECK_EQ(P(MKV, "h264", "aac") == Playable::Maybe, true);
	CHECK_EQ(P(MKV, "h264", "opus") == Playable::Maybe, true);
	CHECK_EQ(P(MKV, "vp9", "aac") == Playable::Maybe, true);
	CHECK_EQ(P(MKV, "", "flac") == Playable::Maybe, true);
	CHECK_EQ(P(MP4, "", "alac") == Playable::Maybe, true);
	CHECK_EQ(P(MP4, "h264", "alac") == Playable::Maybe, true);
	CHECK_EQ(P("ogg", "theora", "vorbis") == Playable::Maybe, true);
	CHECK_EQ(P("whatever", "h264", "aac") == Playable::Maybe, true);
	CHECK_EQ(P(MP4, "h264", "ac3") == Playable::No, true);	// silent in Chrome and Firefox
	CHECK_EQ(P(MP4, "h264", "eac3") == Playable::No, true);
	CHECK_EQ(P(MKV, "h264", "ac3") == Playable::No, true);
	CHECK_EQ(P("ac3", "", "ac3") == Playable::No, true);
	CHECK_EQ(P("eac3", "", "eac3") == Playable::No, true);
	// no
	CHECK_EQ(P("ape", "", "ape") == Playable::No, true);
	CHECK_EQ(P("asf", "wmv3", "wmav2") == Playable::No, true);
	CHECK_EQ(P("asf", "", "wmav2") == Playable::No, true);
	CHECK_EQ(P(MP4, "h264", "wmapro") == Playable::No, true);
	CHECK_EQ(P(MKV, "h264", "dts") == Playable::No, true);
	CHECK_EQ(P("dts", "", "dts") == Playable::No, true);
	CHECK_EQ(P(MKV, "h264", "truehd") == Playable::No, true);
	CHECK_EQ(P(MP4, "mpeg4", "aac") == Playable::No, true);
	CHECK_EQ(P("avi", "mpeg4", "mp3") == Playable::No, true);
	CHECK_EQ(P("avi", "h264", "aac") == Playable::No, true);
	CHECK_EQ(P("mpeg", "mpeg2video", "mp2") == Playable::No, true);
	CHECK_EQ(P(MP4, "mpeg2video", "aac") == Playable::No, true);
	CHECK_EQ(P("mpegts", "h264", "aac") == Playable::No, true);
	CHECK_EQ(P("avi", "msmpeg4v3", "mp3") == Playable::No, true);
	CHECK_EQ(P(MP4, "", "") == Playable::No, true);
	CHECK_EQ(P("", "", "") == Playable::No, true);
	CHECK_EQ(P(MP4, "none", "none") == Playable::No, true);

	// subtitles as WebVTT
	CHECK_EQ(vttTimestamp(3723.4567), std::string("01:02:03.457"));
	CHECK_EQ(vttTimestamp(-1), std::string("00:00:00.000"));
	CHECK_EQ(vttTimestamp(0.5), std::string("00:00:00.500"));
	CHECK_EQ(assCueText("{\\an8}Hello\\Nworld"), std::string("Hello\nworld"));
	CHECK_EQ(assCueText("a\\hb"), std::string("a b"));
	CHECK_EQ(assCueText("{\\i1}Hi{\\i0} there"), std::string("<i>Hi</i> there"));
	CHECK_EQ(assCueText("x{\\p1}m 0 0 l 10 0 10 10{\\p0}y"), std::string("xy"));
	CHECK_EQ(assCueText("a < b & c, d"), std::string("a &lt; b &amp; c, d"));
	CHECK_EQ(vttCue(1, 2, "Hi"), std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nHi\n\n"));
	CHECK_EQ(vttCue(1, 1, "Hi"), std::string(""));
	CHECK_EQ(vttCue(1, 2, " \n"), std::string(""));
	CHECK_EQ(vttCue(1, 2, "a\n\nb"), std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\na\nb\n\n"));
	CHECK_EQ(subtitleFileToVtt("srt", "\xEF\xBB\xBF" "1\r\n00:00:01,000 --> 00:00:02,500\r\n{\\an8}<i>Hi</i> <font color=red>x</font>\r\nthere\r\n\r\n2\r\n0:00:03,5 --> 0:00:04,000 X1:1\r\n&\r\n"),
		std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.500\n<i>Hi</i> x\nthere\n\n00:00:03.500 --> 00:00:04.000\n&amp;\n\n"));
	CHECK_EQ(subtitleFileToVtt("SRT", "1\n00:00:01,000 --> 00:00:02,000\ncaf\xE9" "\n"),
		std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\ncaf\xC3\xA9" "\n\n"));	// Latin-1
	CHECK_EQ(subtitleFileToVtt("ass",
		"[Script Info]\nTitle: x\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
		"Dialogue: 0,0:00:05.00,0:00:06.50,Default,,0,0,0,,Late, with comma\\Nline2\n"
		"Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,{\\b1}First{\\b0}\nComment: 0,0:00:09.00,0:00:10.00,Default,,0,0,0,,no\n"),
		std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\n<b>First</b>\n\n00:00:05.000 --> 00:00:06.500\nLate, with comma\nline2\n\n"));
	CHECK_EQ(subtitleFileToVtt("vtt", "WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nx\n"), std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nx\n"));
	CHECK_EQ(subtitleFileToVtt("sup", "x"), std::string(""));
	{
		// Shift-JIS "こんにちは" (82 B1 82 F1 82 C9 82 BF 82 CD) with the ja hint; CP1252 "café" by default; UTF-16LE with a BOM
		std::string head = "1\n00:00:01,000 --> 00:00:02,000\n", tail = "\n";
		CHECK_EQ(subtitleFileToVtt("srt", head + "\x82\xB1\x82\xF1\x82\xC9\x82\xBF\x82\xCD" + tail, "ja"),
			std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\n\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF\n\n"));
		CHECK_EQ(subtitleFileToVtt("srt", head + "caf\xE9 \x93q\x94" + tail),
			std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\ncaf\xC3\xA9 \xE2\x80\x9Cq\xE2\x80\x9D\n\n"));
		std::string u16 = "\xFF\xFE";
		for (char c : head + "Hi" + tail)
		{
			u16 += c;
			u16 += '\0';
		}
		CHECK_EQ(subtitleFileToVtt("srt", u16), std::string("WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nHi\n\n"));
	}
	CHECK_EQ(imageSubtitleCodec("hdmv_pgs_subtitle"), true);
	CHECK_EQ(imageSubtitleCodec("dvd_subtitle"), true);
	CHECK_EQ(imageSubtitleCodec("subrip"), false);

	// snapshotChanged
	{
		WebSnapshot a;
		a.path = "0/a.mp3";
		a.title = "T";
		a.duration = 200;
		a.position = 10;
		a.positionAtMs = 100000;
		a.volume = 50;
		a.loop = "no";
		a.chapters = {{"One", 0}, {"Two", 60}};
		WebSnapshot b = a;
		CHECK_EQ(snapshotChanged(a, b), false);
		// time passes at the normal speed: the position follows, no push
		b.positionAtMs = 105000;
		b.position = 15;
		CHECK_EQ(snapshotChanged(a, b), false);
		b.position = 16.4;
		CHECK_EQ(snapshotChanged(a, b), false);
		b.position = 16.6;
		CHECK_EQ(snapshotChanged(a, b), true);
		b.position = 13.4;
		CHECK_EQ(snapshotChanged(a, b), true);
		b.position = 13.6;
		CHECK_EQ(snapshotChanged(a, b), false);
		// a seek
		b.position = 100;
		CHECK_EQ(snapshotChanged(a, b), true);
		// position and its clock alone, no time between: a small move is fine, a jump isn't
		b = a;
		b.position = 11;
		CHECK_EQ(snapshotChanged(a, b), false);
		b.position = 12;
		CHECK_EQ(snapshotChanged(a, b), true);
		// nothing playing: time passing is no change
		{
			WebSnapshot idle, idle2;
			idle.positionAtMs = 1000;
			idle2.positionAtMs = 20000;
			CHECK_EQ(snapshotChanged(idle, idle2), false);
		}
		// speed multiplies the elapsed time
		a.speed = 2;
		b = a;
		b.positionAtMs = 105000;
		b.position = 20;
		CHECK_EQ(snapshotChanged(a, b), false);
		b.position = 15;
		CHECK_EQ(snapshotChanged(a, b), true);
		a.speed = 1;
		// paused: the position stays put
		a.paused = true;
		b = a;
		b.positionAtMs = 105000;
		b.position = 10.5;
		CHECK_EQ(snapshotChanged(a, b), false);
		b.position = 15;
		CHECK_EQ(snapshotChanged(a, b), true);
		a.paused = false;
		// the clock going backwards counts as no time
		b = a;
		b.positionAtMs = 90000;
		b.position = 10;
		CHECK_EQ(snapshotChanged(a, b), false);
		// every other field
		auto differs = [&](const std::function<void(WebSnapshot&)>& f)
		{
			WebSnapshot c = a;
			f(c);
			return snapshotChanged(a, c);
		};
		CHECK_EQ(differs([](WebSnapshot& s) { s.path = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.title = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.artist = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.album = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.kind = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.sourceKind = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.sourceTitle = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.sourceId = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.index = 1; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.count = 1; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.loading = true; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.paused = true; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.duration = 201; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.speed = 1.5; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.volume = 51; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.eqOn = true; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.eqPreset = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.eqGains[9] = 1; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.fx = "room"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.loop = "all"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.shuffled = true; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.chapters[1].title = "x"; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.chapters[1].start = 61; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.chapters.pop_back(); }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.chapter = 1; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.clients = 2; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.playlistSerial = 3; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.showHiddenFolders = true; }), true);
		CHECK_EQ(differs([](WebSnapshot& s) { s.mangaOn = true; }), true);

		WebSnapshot j;
		j.path = "0/M\"x\\.mp3";
		j.kind = "audio";
		j.sourceKind = "playlist";
		j.sourceId = "Road.m3u";
		j.count = 2;
		j.position = 1.5;
		j.positionAtMs = 42;
		j.speed = 1;
		j.eqGains[0] = -3;
		j.chapters = {{"A", 0}};
		j.chapter = 0;
		j.loop = "one";
		j.clients = 1;
		j.screen = "browser";
		CHECK_EQ(toJson(j), std::string("{\"path\":\"0/M\\\"x\\\\.mp3\",\"title\":\"\",\"artist\":\"\",\"album\":\"\",\"kind\":\"audio\","
			"\"source\":{\"kind\":\"playlist\",\"title\":\"\",\"id\":\"Road.m3u\",\"index\":0,\"count\":2},\"screen\":\"browser\",\"loading\":false,"
			"\"paused\":false,\"position\":1.5,\"positionAt\":42,\"duration\":0,\"speed\":1,\"volume\":0,\"volumeMax\":100,"
			"\"eq\":{\"on\":false,\"preset\":\"\",\"gains\":[-3,0,0,0,0,0,0,0,0,0]},\"fx\":\"\",\"loop\":\"one\","
			"\"shuffled\":false,\"shuffleMode\":false,\"chapters\":[{\"title\":\"A\",\"start\":0}],\"chapter\":0,\"tracks\":null,"
			"\"clients\":1,\"session\":{\"boot\":0,\"v\":0},\"playlistSerial\":0,\"liked\":false,\"showHiddenFolders\":false,\"keepPlaying\":true,\"mangaOn\":false,\"incognito\":false,"
		"\"theme\":\"yellow\",\"themeBg\":\"#000000\",\"sleep\":{\"kind\":\"off\",\"label\":\"\",\"warn\":false,\"at\":\"\",\"minutes\":0,\"snooze\":10,\"word\":\"song\"}}"));

		// the handheld's screen (its player left, or back to it) is news: the dashboard says "in the background"
		{
			WebSnapshot x = j, y = j;
			y.screen = "player";
			CHECK_EQ(snapshotChanged(x, y), true);
		}

		// a video's tracks: listed, and a change of choice is news
		WebSnapshot v;
		v.hasTracks = true;
		v.audioTracks = {{1, "English", true, true, false, false}, {2, "Track 2", false, false, false, false}};
		v.subTracks = {{1, "French \u00b7 SRT", false, false, true, true}};
		v.aid = 1;
		std::string vj = toJson(v);
		CHECK_EQ(vj.find("\"tracks\":{\"audio\":[{\"id\":1,\"label\":\"English\",\"selected\":true,\"default\":true,"
			"\"forced\":false,\"external\":false,\"lang\":\"\"},{\"id\":2,") != std::string::npos, true);
		CHECK_EQ(vj.find("\"forced\":true,\"external\":true,\"lang\":\"\"}],\"aid\":1,\"sid\":0}") != std::string::npos, true);
		WebSnapshot v2 = v;
		CHECK_EQ(snapshotChanged(v, v2), false);
		v2.audioTracks[0].selected = false;
		v2.audioTracks[1].selected = true;
		v2.aid = 2;
		CHECK_EQ(snapshotChanged(v, v2), true);
		v2 = v;
		v2.sid = 1;
		CHECK_EQ(snapshotChanged(v, v2), true);
	}

	// webTitle: the name less its extension, and a song's less its track number
	{
		CHECK_EQ(webTitle("/m/01 Sunny Peel.mp3"), std::string("Sunny Peel"));
		CHECK_EQ(webTitle("/m/01. Sunny Peel.flac"), std::string("Sunny Peel"));
		CHECK_EQ(webTitle("/m/01 - Sunny Peel.ogg"), std::string("Sunny Peel"));
		CHECK_EQ(webTitle("/m/1 - Intro.mp3"), std::string("Intro"));
		CHECK_EQ(webTitle("/m/07_Outro.mp3"), std::string("Outro"));
		CHECK_EQ(webTitle("/m/2 Fast.mp3"), std::string("2 Fast"));
		CHECK_EQ(webTitle("/m/1984.mp3"), std::string("1984"));
		CHECK_EQ(webTitle("/m/01.mp3"), std::string("01"));
		CHECK_EQ(webTitle("/m/Song.mp3"), std::string("Song"));
		CHECK_EQ(webTitle("/v/01 Pilot.mkv"), std::string("01 Pilot"));	// a video keeps its number
		CHECK_EQ(webTitle("/v/.hidden"), std::string(".hidden"));
		CHECK_EQ(webTitle("/m/01 Sunny Peel.mp3", "01 Sunny Peel.mp3"), std::string("Sunny Peel"));	// mpv's name: no tag
		CHECK_EQ(webTitle("/m/01 Sunny Peel.mp3", "Sunny Peel (Live)"), std::string("Sunny Peel (Live)"));
		CHECK_EQ(webTitle("/m/01 Sunny Peel.mp3", ""), std::string("Sunny Peel"));
	}

	// moveEntriesTo
	{
		auto mk = [](const std::string& order)
		{
			std::vector<PlaylistEntry> v;
			for (char c : order) { PlaylistEntry e; e.path = std::string("/") + c; v.push_back(e); }
			return v;
		};
		auto str = [](const std::vector<PlaylistEntry>& v) { std::string s; for (auto& e : v) s += e.path.back(); return s; };
		auto v = mk("abcdef");
		auto remap = moveEntriesTo(v, {1, 3}, 0);
		CHECK_EQ(str(v), std::string("bdacef"));
		CHECK_EQ(remap, (std::vector<int>{2, 0, 3, 1, 4, 5}));
		v = mk("abcdef");
		remap = moveEntriesTo(v, {1, 3}, 2);	// starting at index 2 of the final list
		CHECK_EQ(str(v), std::string("acbdef"));
		CHECK_EQ(remap, (std::vector<int>{0, 2, 1, 3, 4, 5}));
		v = mk("abcdef");
		moveEntriesTo(v, {0, 1}, 4);	// 4 of the 4 left: the end
		CHECK_EQ(str(v), std::string("cdefab"));
		v = mk("abcdef");
		moveEntriesTo(v, {0, 1}, 2);
		CHECK_EQ(str(v), std::string("cdabef"));
		v = mk("abcdef");
		moveEntriesTo(v, {4, 5}, 100);	// clamped
		CHECK_EQ(str(v), std::string("abcdef"));
		v = mk("abcdef");
		moveEntriesTo(v, {0}, 100);
		CHECK_EQ(str(v), std::string("bcdefa"));
		v = mk("abcdef");
		moveEntriesTo(v, {5}, -5);
		CHECK_EQ(str(v), std::string("fabcde"));
		v = mk("abcdef");
		moveEntriesTo(v, {2, 4, 0}, 1);	// order kept (a, c, e), not the set's insertion order
		CHECK_EQ(str(v), std::string("bacedf"));
		v = mk("abcdef");
		remap = moveEntriesTo(v, {}, 2);
		CHECK_EQ(str(v), std::string("abcdef"));
		CHECK_EQ(remap, (std::vector<int>{0, 1, 2, 3, 4, 5}));
		v = mk("abc");
		moveEntriesTo(v, {0, 1, 2}, 1);	// everything selected: nothing moves
		CHECK_EQ(str(v), std::string("abc"));
		v = mk("abc");
		moveEntriesTo(v, {7, -1}, 1);	// out of range ones are ignored
		CHECK_EQ(str(v), std::string("abc"));
		v = mk("");
		remap = moveEntriesTo(v, {0}, 0);
		CHECK_EQ(v.size(), size_t(0));
		CHECK_EQ(remap.size(), size_t(0));
		// the remap lines up with the old indexes
		v = mk("abcdef");
		auto before = v;
		remap = moveEntriesTo(v, {3, 5}, 1);
		for (size_t i = 0; i < before.size(); i++) CHECK_EQ(v[remap[i]].path, before[i].path);
	}
}

static void testCrashLog()
{
	namespace cl = bp::crashlog;
	char t[48];
	CHECK_EQ(std::string(t, cl::formatTime(t, sizeof t, 0, 0)), std::string("1970-01-01 00:00:00 +0000"));
	CHECK_EQ(std::string(t, cl::formatTime(t, sizeof t, 1794225792, 7 * 3600)), std::string("2026-11-09 19:03:12 +0700"));
	CHECK_EQ(std::string(t, cl::formatTime(t, sizeof t, 951782400, -5 * 3600 - 1800)), std::string("2000-02-28 18:30:00 -0530"));
	CHECK_EQ(std::string(t, cl::formatTime(t, 10, 0, 0)), std::string("1970-01-01"));	// never past the buffer

	std::string a = "=== crash A ===\nline\n\n", b = "=== crash B ===\nx\n\n", c = "=== crash C ===\nyy\n\n";
	std::string all = a + b + c;
	CHECK_EQ(cl::trimmed(all, all.size()), all);
	CHECK_EQ(cl::trimmed(all, all.size() - 1), b + c);
	CHECK_EQ(cl::trimmed(all, c.size()), c);
	CHECK_EQ(cl::trimmed(all, c.size() - 1), std::string());
	// a mark inside a line isn't an entry's start
	CHECK_EQ(cl::trimmed("=== crash A ===\nsaid === crash B\n", 20), std::string());

	char dir[] = "/tmp/bp-crash-XXXXXX";
	if (!mkdtemp(dir)) { failures++; return; }
	std::string path = std::string(dir) + "/crash.log";
	std::string big;
	for (int i = 0; big.size() < 200 * 1024; i++)
		big += "=== crash " + std::to_string(i) + " ===\n" + std::string(900, 'x') + "\n\n";
	{ std::ofstream(path, std::ios::binary) << big; }
	CHECK_EQ(cl::trimFile(path, cl::CAP - cl::ENTRY_MAX, cl::KEEP), true);
	std::ifstream in(path, std::ios::binary);
	std::string kept((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	CHECK_EQ(kept.size() <= cl::KEEP && kept.size() > cl::KEEP - 1024, true);
	CHECK_EQ(kept.rfind(cl::MARK, 0), (size_t)0);
	CHECK_EQ(big.compare(big.size() - kept.size(), kept.size(), kept), 0);	// the newest part
	CHECK_EQ(cl::trimFile(path, cl::CAP - cl::ENTRY_MAX, cl::KEEP), false);	// under the limit: left alone
	struct stat st;
	CHECK_EQ(stat((path + ".tmp").c_str(), &st) != 0, true);
	unlink(path.c_str());
	rmdir(dir);
}


// ---- the playback Session's reducer (docs/design/session.md §6) ----

namespace
{
	// a session driven by hand: each origin's seq grows, the basis is what it last saw (the latest, unless given)
	struct Sim
	{
		Session s;
		int64_t now = 100000;
		std::map<std::string, uint64_t> seqs;
		std::vector<Effect> fx;	// everything since the last clear
		Result last;
		Sim() { s.boot = 7; }
		Intent mk(IntentType t, const std::string& origin = "hh")
		{
			Intent i;
			i.type = t;
			i.origin = origin;
			i.seq = ++seqs[origin];
			i.basis = s.v;
			return i;
		}
		Result go(const Intent& i)
		{
			Result r = apply(s, i, now);
			std::string bad = checkTransition(s, i, r, now);
			if (!bad.empty())
			{
				failures++;
				fprintf(stderr, "session: %s (after %s)\n", bad.c_str(), intentName(i.type));
			}
			s = r.s;
			last = r;
			fx.insert(fx.end(), r.fx.begin(), r.fx.end());
			return r;
		}
		Result open(int count, int index, const std::string& tab = "")
		{
			Intent i = mk(IntentType::Open, tab.empty() ? "hh" : tab);
			for (int k = 0; k < count; k++)
			{
				char p[32];
				snprintf(p, sizeof p, "/m/%02d.mp4", k);
				i.queue.push_back(p);
			}
			i.index = index;
			i.source.title = "Films";
			if (!tab.empty())
			{
				i.hasOut = true;
				i.out = browserOut(tab);
			}
			return go(i);
		}
		Result report(IntentType t, const std::string& origin, uint64_t load, double tPos = 0, bool playing = true, bool audio = false)
		{
			Intent i = mk(t, origin);
			i.load = load;
			i.dur = 100;
			i.t = tPos;
			i.playing = playing;
			i.audioOnly = audio;
			i.reason = "format";
			return go(i);
		}
		Result loaded(bool audio = false) { return report(IntentType::Loaded, outOrigin(s), s.load, 0, true, audio); }
		Result step(int n, const std::string& origin = "hh")
		{
			Intent i = mk(IntentType::Step, origin);
			i.n = n;
			return go(i);
		}
		Result output(const Output& to, const std::string& origin, uint64_t basis, double at = -1)
		{
			Intent i = mk(IntentType::SetOutput, origin);
			i.hasOut = true;
			i.out = to;
			i.basis = basis;
			if (at >= 0) { i.hasT = true; i.t = at; }
			return go(i);
		}
		Result host(IntentType t, const std::string& tab = "")
		{
			Intent i;
			i.type = t;
			i.path = tab;
			return go(i);
		}
		// A (or the page's play button): the opposite of what it knows, resolved at the edge
		Result toggle(const std::string& origin = "hh") { return go(mk(s.playing ? IntentType::Pause : IntentType::Play, origin)); }
		int count(Effect::Kind k, const std::vector<Effect>& list) const
		{
			int n = 0;
			for (auto& e : list) n += e.kind == k;
			return n;
		}
		bool said(const std::string& text) const
		{
			for (auto& e : fx)
				if (e.kind == Effect::Note && e.text == text) return true;
			return false;
		}
	};
}

// The redesign kit's layout maths (src/kitlayout.h): rows, the transport, the bar's marks, the sheet, the player
// the kit's variants (docs/notes/2026-11-18-kit-variants.md): one small test each, sizes and hit rects
static bool insidePanel(const lay::Box& b) { return b.x >= 0 && b.y >= 0 && b.x + b.w <= 640 && b.y + b.h <= 480; }
static bool overlaps(const lay::Box& a, const lay::Box& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

static void testKitVariantStatus()
{
	using namespace lay;
	// items run right to left, 8 apart; the left edge is the last one's
	StatusRow r = statusRow(624, {40, 24, 16});
	CHECK_EQ(r.x[0], 584);
	CHECK_EQ(r.x[1], 552);
	CHECK_EQ(r.x[2], 528);
	CHECK_EQ(r.left, 528);
	CHECK_EQ(statusRow(624, {}).left, 624);
	CHECK_EQ(badgeW(30, false), 40);
	CHECK_EQ(badgeW(30, true), 60);
	CHECK(!boostBadgeShown(100));
	CHECK(boostBadgeShown(105));
	CHECK(!boostBadgeDanger(120));
	CHECK(boostBadgeDanger(125));
}

static void testKitVariantMiniBar()
{
	using namespace lay;
	MiniBar m = miniBar();
	CHECK_EQ(m.box.h, 52);
	CHECK_EQ(m.box.x, 12);
	CHECK_EQ(m.box.x + m.box.w, 628);
	CHECK_EQ(m.box.y + m.box.h, 480 - 38);
	CHECK_EQ(m.mark.w, 56);
	CHECK_EQ(m.mark.h, 42);
	CHECK(m.box.hit(m.mark.x, m.mark.y) && m.box.hit(m.mark.x + m.mark.w - 1, m.mark.y + m.mark.h - 1));
	CHECK(m.textX > m.mark.x + m.mark.w);
	CHECK_EQ(m.line.h, 3);
	CHECK_EQ(m.line.y + m.line.h + 2, m.box.y + m.box.h);
}

static void testKitVariantFilters()
{
	using namespace lay;
	FilterChips c = filterChips({16, 100, 608, CHIP_STRIP}, {60, 80, 70});
	CHECK_EQ((int)c.chip.size(), 3);
	CHECK_EQ(c.chip[0].h, 44);
	CHECK_EQ(c.hit[0].h, 44);
	CHECK_EQ(c.chip[1].x, c.chip[0].x + 60 + CHIP_GAP);
	// no dead strip between two chips: the gap's middle belongs to one of them
	CHECK_EQ(filterAt(c, 16 + 60 + 2, 128), 0);
	CHECK_EQ(filterAt(c, 16 + 60 + 4, 128), 1);
	CHECK_EQ(filterAt(c, 16 + 60, 100 + 43), 0);
	CHECK_EQ(filterAt(c, 16 + 60, 99), -1);
}

static void testKitVariantForm()
{
	using namespace lay;
	FormRow f = formRow({16, 150, 608, FORM_ROW});
	CHECK_EQ(f.row.h, 46);
	CHECK_EQ(f.label.w + 12, FORM_LABEL);
	CHECK_EQ(f.value.x, f.label.x + f.label.w + 12);
	CHECK(f.value.x + f.value.w <= 16 + 608);
	Box k[2];
	formKeys(k);
	CHECK_EQ(k[0].h, 56);
	CHECK(!overlaps(k[0], k[1]));
	CHECK_EQ(k[1].x + k[1].w, 624);
	CHECK(k[0].y + k[0].h <= 480 - HINTS_H);
}

static void testKitVariantAlert()
{
	using namespace lay;
	for (int lines = 1; lines <= 3; lines++)
	{
		AlertSheet a = alertSheet(lines);
		CHECK(a.sheet.box.h >= 226);
		CHECK(insidePanel(a.sheet.box));
		CHECK_EQ(a.key.h, 56);
		CHECK_EQ(a.key.w, 640 - 2 * SHEET_PAD);
		CHECK(a.text.y + a.text.h <= a.key.y);
		CHECK(a.key.y + a.key.h <= a.sheet.hints.y);
		CHECK(a.text.y >= a.sheet.bodyY);
	}
}

static void testKitVariantConfirm()
{
	using namespace lay;
	ConfirmSheet c = confirmSheet(2, false);
	CHECK(c.sheet.box.h >= 240 && c.sheet.box.h <= 320);
	CHECK_EQ(c.safe.h, 56);
	CHECK(c.safe.x < c.action.x);
	CHECK(!overlaps(c.safe, c.action));
	CHECK_EQ(c.action.x + c.action.w, 640 - SHEET_PAD);
	CHECK(c.text.y + c.text.h <= c.safe.y);
	// a third key: three of one width across the sheet, the spare unit to the last (197, 197, 198)
	ConfirmSheet t = confirmSheet(2, false, true);
	CHECK_EQ(t.safe.w, 197);
	CHECK_EQ(t.action.w, 197);
	CHECK_EQ(t.third.w, 198);
	CHECK_EQ(t.safe.x, c.safe.x);
	CHECK(!overlaps(t.safe, t.action) && !overlaps(t.action, t.third));
	CHECK_EQ(t.third.x + t.third.w, 640 - SHEET_PAD);
	CHECK_EQ(t.third.y, t.safe.y);
	CHECK_EQ(t.safe.h, 56);
	CHECK_EQ(t.text.y + t.text.h <= t.safe.y, true);
	ConfirmSheet f = confirmSheet(2, true);
	CHECK(f.foot.w > 0 && f.foot.y >= f.text.y + f.text.h);
	CHECK(f.foot.y + f.foot.h <= f.safe.y + f.safe.h + 40);
	CHECK(f.safe.y + f.safe.h <= f.foot.y);
	CHECK(f.sheet.box.h >= c.sheet.box.h);
}

static void testKitLayoutReaders()
{
	using namespace lay;
	{
		// the Manga reader's page: the slider under the header, the surface, the row of six; nothing overlaps and
		// everything stays above the hint bar
		MangaReadPage m = mangaReadPage();
		CHECK_EQ(m.from.y, READER_TOP);
		CHECK(m.sliderHit.y + m.sliderHit.h <= m.surface.y + SP6);
		// the pad takes all the height: it ends one gap above the keys, and the keys one gap above the hint bar
		CHECK_EQ(m.surface.y + m.surface.h, m.row[MRK_PAGES].y - GAP);
		CHECK_EQ(m.row[MRK_PAGES].y + m.row[MRK_PAGES].h, PANEL_H - HINTS_H - GAP);
		CHECK_EQ(m.row[MRK_PAGES].h, 64);
		CHECK(m.end.y >= m.surface.y && m.end.y + m.end.h <= m.surface.y + m.surface.h);
		CHECK_EQ(m.row[MRK_PREV].x, MARGIN);
		CHECK_EQ(m.row[MRK_NEXT].x + m.row[MRK_NEXT].w, PANEL_W - MARGIN);
		for (int i = 0; i + 1 < MANGA_READ_KEYS; i++)
		{
			CHECK(!overlaps(m.row[i], m.row[i + 1]));
			CHECK(m.row[i].w >= (i == MRK_PREV ? MANGA_READ_END_W : 100));
		}
		CHECK(m.row[0].y + m.row[0].h <= PANEL_H - HINTS_H);
		CHECK_EQ(m.row[MRK_VIEW].hit(m.row[MRK_VIEW].x + 4, READER_ROW_Y + 4), true);
		// the Pages sheet's tabs sit in its header, clear of the grid
		PagesSheet ps = pagesSheet();
		Box t = pagesTabs(ps);
		CHECK(t.y >= ps.sheet.box.y && t.y + t.h <= ps.view.y);
		CHECK(t.x + t.w < PANEL_W - SHEET_PAD - 150);
	}
	// the readers' header: back at the left, the bookmark and More at the right, the title's room between them
	ReaderHeader h = readerHeader({0, 0, PANEL_W, SHELL_HEAD}, true);
	CHECK_EQ(h.back.x, 10);
	CHECK_EQ(h.more.x + h.more.w, PANEL_W - 10);
	CHECK(h.bookmark.x < h.more.x && h.bookmark.y + h.bookmark.h <= SHELL_HEAD);
	CHECK(!overlaps(h.bookmark, h.more));
	CHECK_EQ(h.bookmarkHit.hit(h.bookmark.x + 2, 10), true);
	CHECK_EQ(h.moreHit.hit(h.more.x + 2, 10), true);
	CHECK_EQ(h.title.x, 72);
	CHECK_EQ(h.title.x + h.title.w, h.bookmark.x - SP8);
	CHECK_EQ(h.crumb.y > h.title.y, true);
	CHECK(h.title.y >= 0 && h.crumb.y + h.crumb.h <= SHELL_HEAD);
	ReaderHeader p = readerHeader({0, 0, PANEL_W, SHELL_HEAD}, false);
	CHECK_EQ(p.bookmark.w, 0);
	CHECK_EQ(p.title.x + p.title.w, p.more.x - SP8);
	CHECK_EQ(p.strip.more.x, h.strip.more.x);

	// the comic's page surface: its label, chevrons and note inside it, the chevrons at its sides, a strip has none
	{
		Box area{16, 70, 608, 260};
		ReaderSurface pg = readerSurface(area, false), st = readerSurface(area, true);
		for (const Box* b : {&pg.pill, &pg.chevL, &pg.chevR, &pg.note})
			CHECK(b->x >= area.x && b->x + b->w <= area.x + area.w && b->y >= area.y && b->y + b->h <= area.y + area.h);
		CHECK(!overlaps(pg.chevL, pg.chevR) && !overlaps(pg.chevL, pg.note) && !overlaps(pg.chevR, pg.note));
		CHECK(pg.chevL.x < pg.chevR.x);
		CHECK_EQ(st.chevL.w, 0);
		CHECK_EQ(st.pill.x + st.pill.w / 2, area.x + area.w / 2);
	}

	// a PDF's page reader: every box on the panel, between the header and the hints, none over another; the keys'
	// row and the slider's row ending on the margins
	for (bool strip : {false, true})
	{
		ReaderPage l = readerPage(strip);
		std::vector<Box> all = {l.from, l.track, l.to, l.row[0], l.row[1], l.row[2], l.row[3]};
		if (strip) all.push_back(l.surface);
		else
		{
			all.insert(all.end(), {l.pan, l.keys[0], l.keys[1], l.keys[2], l.keys[3], l.fit, l.help});
			CHECK_EQ(l.surface.w, 0);
			CHECK_EQ(l.keys[1].x + l.keys[1].w, PANEL_W - MARGIN);
			CHECK_EQ(l.fit.x + l.fit.w, PANEL_W - MARGIN);
			CHECK(l.keys[0].y == l.keys[1].y && l.keys[2].y > l.keys[0].y);
			CHECK(l.track.y > l.pan.y + l.pan.h);
		}
		if (strip) CHECK_EQ(l.pan.w, 0);
		for (size_t i = 0; i < all.size(); i++)
		{
			CHECK(insidePanel(all[i]) && all[i].w > 0 && all[i].y >= SHELL_HEAD && all[i].y + all[i].h <= PANEL_H - HINTS_H);
			for (size_t j = i + 1; j < all.size(); j++) CHECK(!overlaps(all[i], all[j]));
		}
		CHECK_EQ(l.row[0].x, MARGIN);
		CHECK_EQ(l.row[3].x + l.row[3].w, PANEL_W - MARGIN);
		CHECK_EQ(l.row[1].w, l.row[2].w);
		CHECK_EQ(l.to.x + l.to.w, PANEL_W - MARGIN);
		CHECK(l.sliderHit.hit(l.track.x + 5, l.track.y + 5) && !overlaps(l.sliderHit, l.row[0]));
		CHECK(strip ? !overlaps(l.sliderHit, l.surface) : !overlaps(l.sliderHit, l.pan));
		// no dead band: the keys one gap above the hint bar, and above them one gap to the pad (a strip) or to the
		// slider's row under the page (one page); the keys keep their size
		CHECK_EQ(l.row[0].y + l.row[0].h, PANEL_H - HINTS_H - GAP);
		CHECK_EQ(l.row[0].h, 64);
		if (strip) CHECK_EQ(l.surface.y + l.surface.h, l.row[0].y - GAP);
		else
		{
			CHECK_EQ(l.from.y + l.from.h, l.row[0].y - GAP);
			CHECK_EQ(l.pan.y + l.pan.h, l.from.y - GAP);
			CHECK(l.help.y + l.help.h <= l.pan.y + l.pan.h && l.help.h >= 36);
		}
	}
	// the text reader: the slider, the pad down to one gap above the keys, the keys one gap above the hint bar
	{
		ReaderText t = readerText();
		CHECK(t.bar.y >= SHELL_HEAD && t.pad.y == t.bar.y + t.bar.h + GAP);
		CHECK_EQ(t.pad.y + t.pad.h, t.row[0].y - GAP);
		CHECK_EQ(t.row[0].y + t.row[0].h, PANEL_H - HINTS_H - GAP);
		CHECK_EQ(t.pad.x, MARGIN);
		CHECK_EQ(t.pad.x + t.pad.w, PANEL_W - MARGIN);
		CHECK_EQ(t.row[4].x + t.row[4].w, PANEL_W - MARGIN);
		for (int i = 0; i < READER_TEXT_KEYS; i++)
		{
			CHECK(insidePanel(t.row[i]) && t.row[i].h == READER_TEXT_KEY_H && t.row[i].y == t.row[0].y);
			if (i > 0) CHECK(!overlaps(t.row[i - 1], t.row[i]));
		}
		CHECK_EQ(t.row[0].w, 134);
		// Find: its keys where the row is, its line in the hint bar's place (under the keys, clear of them and the
		// pad), and the ground over both the row and the hint bar, so neither shows under it
		CHECK(insidePanel(t.findLine) && t.findLine.y >= t.findKeys[0].y + t.findKeys[0].h + GAP);
		CHECK_EQ(t.findLine.y, PANEL_H - HINTS_H);
		CHECK_EQ(t.findLine.y + t.findLine.h, PANEL_H);
		CHECK(t.findCover.y > t.pad.y + t.pad.h && t.findCover.y <= t.row[0].y && t.findCover.y + t.findCover.h == PANEL_H);
		CHECK(t.findCover.x == 0 && t.findCover.w == PANEL_W);
		for (int i = 0; i < 3; i++)
		{
			CHECK(t.findKeys[i].y == t.row[0].y && t.findKeys[i].h == READER_TEXT_KEY_H && !overlaps(t.findKeys[i], t.findLine));
			if (i > 0) CHECK(!overlaps(t.findKeys[i - 1], t.findKeys[i]));
		}
		CHECK_EQ(t.findKeys[0].x, MARGIN);
		CHECK_EQ(t.findKeys[2].x + t.findKeys[2].w, PANEL_W - MARGIN);
	}

	// Fullscreen's navigation: a sheet on the panel's lower part, everything inside it and nothing over another; with
	// chapters four steps, without them the two page keys across the row; the way out where the reader's row is
	{
		ReaderPage l = readerPage(true);
		for (bool chapters : {false, true})
		{
			ReaderFullNav f = readerFullNav(chapters);
			CHECK(insidePanel(f.sheet) && f.sheet.x == 0 && f.sheet.w == PANEL_W && f.sheet.y + f.sheet.h == PANEL_H);
			std::vector<const Box*> all{&f.title, &f.page, &f.sliderHit, &f.row[0], &f.row[1], &f.row[2]};
			for (int i = 0; i < FULL_NAV_STEPS; i++)
				if (f.step[i].w > 0) all.push_back(&f.step[i]);
			CHECK_EQ((int)all.size(), chapters ? 10 : 8);
			for (const Box* b : all)
				CHECK(b->w > 0 && b->x >= MARGIN && b->x + b->w <= PANEL_W - MARGIN && b->y >= f.sheet.y && b->y + b->h <= PANEL_H - SP8);
			for (size_t i = 0; i < all.size(); i++)
				for (size_t j = i + 1; j < all.size(); j++) CHECK(!overlaps(*all[i], *all[j]));
			CHECK(f.sliderHit.hit(f.track.x + 5, f.track.y + 5) && f.track.x > f.sliderHit.x);
			for (int i = 0; i < FULL_NAV_STEPS; i++) CHECK(f.step[i].w == 0 || (f.step[i].h >= 44 && f.step[i].w >= 120));
			CHECK(f.step[1].w > 0 && f.step[2].w > 0 && f.step[1].x < f.step[2].x);
			CHECK((f.step[0].w > 0) == chapters && (f.step[3].w > 0) == chapters);
			for (const Box& b : f.row) CHECK(b.h >= 44 && b.w >= 160);
			CHECK(overlaps(f.row[2], l.row[2]) || overlaps(f.row[2], l.row[3]));
			// a tap in the panel's middle, which raised it, lands above it: the same place puts it away
			CHECK(!f.sheet.hit(PANEL_W / 2, PANEL_H / 2));
		}
		// its taps: the panel's middle is the bar's, the edges turn (top / bottom down a strip, the sides of a page)
		CHECK_EQ(readerFullTap(PANEL_W / 2, PANEL_H / 2, false), 0);
		CHECK_EQ(readerFullTap(PANEL_W / 2, PANEL_H / 2, true), 0);
		CHECK_EQ(readerFullTap(PANEL_W / 2, 20, false), -1);
		CHECK_EQ(readerFullTap(PANEL_W / 2, PANEL_H - 20, false), 1);
		CHECK_EQ(readerFullTap(20, PANEL_H / 2, false), 0);	// (a strip's sides are its middle too)
		CHECK_EQ(readerFullTap(20, PANEL_H / 2, true), -1);
		CHECK_EQ(readerFullTap(PANEL_W - 20, PANEL_H / 2, true), 1);
		CHECK_EQ(readerFullTap(PANEL_W / 2, 20, true), 0);
		// the middle is the larger part either way
		CHECK(PANEL_H * FULL_TAP_EDGE_PCT / 100 * 2 < PANEL_H / 2 + PANEL_H / 8);
	}

	// the Pages sheet: three rows of six a screenful, the cells spread from the view's left to its right, none over
	// another, the picture and its number inside the cell
	{
		PagesSheet ps = pagesSheet();
		CHECK(ps.view.h >= 3 * PAGES_ROW_H && ps.view.y >= ps.sheet.rowsY && ps.view.y + ps.view.h <= ps.sheet.hints.y);
		Box row{ps.view.x, ps.view.y, ps.view.w, PAGES_ROW_H};
		for (int c = 0; c < PAGES_COLS; c++)
		{
			PagesCell pc = pagesCell(row, c);
			CHECK(pc.cell.h <= PAGES_ROW_H && pc.thumb.x >= pc.cell.x && pc.thumb.x + pc.thumb.w <= pc.cell.x + pc.cell.w);
			CHECK(pc.number.y >= pc.thumb.y + pc.thumb.h && pc.number.y + pc.number.h <= pc.cell.y + pc.cell.h);
			if (c > 0) CHECK(!overlaps(pc.cell, pagesCell(row, c - 1).cell));
		}
		CHECK_EQ(pagesCell(row, 0).cell.x, ps.view.x);
		CHECK_EQ(pagesCell(row, PAGES_COLS - 1).cell.x + PAGES_CELL_W, ps.view.x + ps.view.w);
		Box vc = viewChoices(ps.sheet.row(0));
		CHECK(vc.x > ps.sheet.row(0).x + 100 && vc.x + vc.w <= ps.sheet.row(0).x + ps.sheet.row(0).w);
	}

	// a download with two keys: Hide and Stop share the busy sheet's row
	BusySheet one = busySheet();
	CHECK_EQ(one.key.w, PANEL_W - 2 * SHEET_PAD);
	CHECK_EQ(one.key2.w, 0);
	BusySheet two = busySheet(true);
	CHECK_EQ(two.key.y, two.key2.y);
	CHECK_EQ(two.key.h, 56);
	CHECK(!overlaps(two.key, two.key2));
	CHECK_EQ(two.key2.x + two.key2.w, PANEL_W - SHEET_PAD);
	CHECK_EQ(two.key.x, one.key.x);

	// the Preview pane's cover picture: a real image (a decoded cover) or, with none, the cover's place
	PaneSpec pane;
	pane.cover = true;
	CHECK(!pane.coverArt);
	{
		auto art = std::make_shared<PaneImage>();
		art->w = 2;
		art->h = 2;
		art->rgba.assign(16, 255);
		pane.coverArt = art;
	}
	CHECK_EQ(pane.coverArt->ok(), true);
	// the storage pane: everything inside the panel with five kinds, the kinds two to a line, nothing over another
	for (int n = 0; n <= 5; n++)
	{
		StoragePane sp = storagePane(n);
		CHECK_EQ((int)sp.kinds.size(), n);
		CHECK_EQ(sp.head.w == 0, n == 0);
		CHECK(sp.where.y + sp.where.h <= sp.figure.y);
		CHECK(sp.figure.y + sp.figure.h <= sp.bar.y);
		CHECK_EQ(sp.bar.h, STORAGE_BAR_H);
		CHECK_EQ(sp.words.x + sp.words.w, sp.bar.x + sp.bar.w);
		for (int i = 0; i < n; i++)
		{
			CHECK(sp.kinds[i].y >= sp.head.y + sp.head.h);
			CHECK(sp.kinds[i].x + sp.kinds[i].w <= sp.bar.x + sp.bar.w);
			CHECK(sp.kinds[i].y + sp.kinds[i].h <= sp.note.y);
			if (i % 2) CHECK(sp.kinds[i - 1].x + sp.kinds[i - 1].w < sp.kinds[i].x && sp.kinds[i - 1].y == sp.kinds[i].y);
		}
		CHECK(sp.note.y + sp.note.h <= sp.keys.y);
		CHECK(sp.keys.y + sp.keys.h <= PANEL_H - 16);
	}
	// its bar's segments: in order, a gap apart, a sliver still seen, never past the bar's end
	{
		Box bar{44, 218, 552, STORAGE_BAR_H};
		std::vector<Box> seg = storageSegments(bar, {0.5, 0.0001, 0, 0.2});
		CHECK_EQ(seg.size(), (size_t)4);
		CHECK_EQ(seg[0].x, bar.x);
		CHECK_EQ(seg[1].w, STORAGE_SEG_MIN);
		CHECK_EQ(seg[2].w, 0);
		CHECK_EQ(seg[1].x, seg[0].x + seg[0].w + STORAGE_SEG_GAP);
		CHECK_EQ(seg[3].x, seg[1].x + seg[1].w + STORAGE_SEG_GAP);
		CHECK(seg[3].x + seg[3].w <= bar.x + bar.w);
		seg = storageSegments(bar, {0.97, 0.0001, 0.0001, 0.03});	// a full card: the widest gives way
		CHECK_EQ(seg[3].x + seg[3].w, bar.x + bar.w);
		CHECK_EQ(storageSegments(bar, {1.0})[0].w, bar.w);
		CHECK_EQ(storageSegments(bar, {0.25})[0].w, bar.w / 4);
	}
	CHECK_EQ(previewPane(true).cover.w, 196);
	CHECK_EQ(previewPane(true).cover.h, 278);
	// an album's art is square; a video's frame runs across the top, the column over its foot
	CHECK_EQ(previewPane(true, false, true).cover.h, 196);
	Pane hero = previewPane(false, false, false, true);
	CHECK_EQ(hero.hero.w, PANEL_W);
	CHECK_EQ(hero.hero.y, 0);
	CHECK(hero.column.y < hero.hero.y + hero.hero.h);
	CHECK(hero.column.y + hero.column.h <= PANEL_H);
	CHECK_EQ(hero.cover.w, 0);
	CHECK_EQ(previewPane(true).hero.w, 0);
	// the welcome: the app's icon 84 square at (44, 34), its text beside it, the ways to start from 142 on the margin
	Pane wl = previewPane(false, true);
	CHECK_EQ(wl.icon.w, 84);
	CHECK_EQ(wl.icon.h, 84);
	CHECK_EQ(wl.icon.x, 44);
	CHECK_EQ(wl.column.x, wl.icon.x + wl.icon.w + 18);
	CHECK_EQ(wl.below.y, 142);
	CHECK(wl.below.y > wl.icon.y + wl.icon.h);
	CHECK_EQ(wl.brandTile.w, 0);
	CHECK_EQ(previewPane(false).icon.w, 0);
	// the Brand mark: a 22 grid, scaled by size / 22, every edge on a whole unit at 22
	// the State card: a centred column from 104, each part under the one before, nothing asked for takes no room
	StateCard sc = stateCard(true, true, true, true);
	CHECK_EQ(sc.tile.y, 104);
	CHECK_EQ(sc.tile.w, 72);
	CHECK_EQ(sc.tile.x * 2 + sc.tile.w, 640);
	CHECK(sc.title.y >= sc.tile.y + sc.tile.h);
	CHECK(sc.line.y >= sc.title.y + sc.title.h);
	CHECK(sc.bar.y >= sc.line.y + sc.line.h);
	CHECK(sc.time.y >= sc.bar.y + sc.bar.h);
	CHECK(sc.hint.y >= sc.time.y + sc.time.h);
	CHECK_EQ(sc.bottom, sc.hint.y + sc.hint.h);
	StateCard bare = stateCard(false, false, false, false);
	CHECK_EQ(bare.line.w, 0);
	CHECK_EQ(bare.bar.w, 0);
	CHECK_EQ(bare.hint.w, 0);
	CHECK(bare.bottom < sc.bottom);
	BrandMark bm = brandMark(20, 16, 22);
	CHECK_EQ((int)bm.body[2], 22);
	CHECK_EQ((int)bm.bar[0], 23);
	CHECK_EQ((int)bm.bar[3], 4);
	CHECK_EQ((int)bm.slate[1], 25);
	CHECK_EQ((int)bm.track[2], 12);
	BrandMark big = brandMark(0, 0, 44);
	CHECK_EQ((int)big.body[2], 44);
	CHECK_EQ((int)big.bar[2], 32);
	CHECK_EQ(big.stripe[1][0], 18.f);	// the second stripe's upper-left, 9 units in
	CHECK_EQ(big.stripe[1][6], 14.f);	// leaning two units (four at double size) to the left at its foot
}

static void testKitVariantBusy()
{
	using namespace lay;
	BusySheet b = busySheet();
	CHECK_EQ(b.bar.h, 12);
	CHECK_EQ(b.key.h, 56);
	CHECK(b.sheet.box.h >= 214 && b.sheet.box.h <= 270);
	CHECK(b.file.y + b.file.h <= b.bar.y);
	CHECK(b.bar.y + b.bar.h <= b.amounts.y);
	CHECK(b.amounts.y + b.amounts.h <= b.key.y);
	CHECK(b.file.y >= b.sheet.bodyY);
}

static void testKitVariantKeyboard()
{
	using namespace lay;
	Keyboard k = keyboard({16, 60, 608, 390}, {100, 90}, {10, 10, 10, 9}, 2);
	CHECK_EQ(k.field.h, 48);
	CHECK_EQ(k.field.x, 16);
	CHECK_EQ(k.field.w, 608);
	CHECK_EQ((int)k.rows.size(), 4);	// the number row, then the letters'
	CHECK_EQ(k.rows[0][0].w, (608 - 9 * KB_GAP) / 10);	// the widest row shares the area's width
	CHECK_EQ(k.rows[0][0].h, 44);	// a finger's least target, so four rows fit
	CHECK_EQ(k.rows[1][0].y, k.rows[0][0].y + 44 + KB_GAP);
	CHECK_EQ(k.rows[0][1].x - (k.rows[0][0].x + k.rows[0][0].w), KB_GAP);
	CHECK(k.rows[0][9].x + k.rows[0][9].w <= 16 + 608);	// no key past the area's right edge
	CHECK(std::abs((k.rows[0][0].x - 16) - (16 + 608 - (k.rows[0][9].x + k.rows[0][9].w))) <= 1);	// centred
	CHECK_EQ(k.rows[3][0].x - k.rows[0][0].x > 0, true);	// a shorter row is indented
	CHECK_EQ((int)k.bottom.size(), 6);	// two toggles, Space, Clear, Del, Done
	CHECK_EQ(k.bottom[0].h, 56);
	CHECK_EQ(k.bottom.back().x + k.bottom.back().w, 16 + 608);	// Done ends on the area's right edge
	CHECK(k.bottom[2].w > 100);	// Space takes the rest
	CHECK(k.special[1].x == k.special[0].x + 100 + GAP);
	CHECK(k.note.y + k.note.h <= 480 - HINTS_H);
	for (auto& r : k.rows[3]) CHECK(!overlaps(r, k.bottom[0]));
	// the shell's own body (Search's page): the keyboard fits it whole, and a key is a touch target still
	Keyboard sk = keyboard({94, 64, 530, 382}, {}, {10, 10, 9, 7}, 2);
	CHECK(sk.special.empty());
	CHECK_EQ((int)sk.rows.size(), 4);
	CHECK(sk.rows[3][0].y + sk.rows[3][0].h <= sk.bottom[0].y);
	CHECK(sk.rows[0][9].x + sk.rows[0][9].w <= 94 + 530);
	CHECK(sk.rows[0][0].x >= 94);
	CHECK(sk.rows[0][0].w >= 44);
	CHECK(sk.note.y + sk.note.h <= 64 + 382);
}

static void testKitVariantVolume()
{
	using namespace lay;
	VolumeBar v = volumeBar({16, 300, 608, 24}, 150);
	CHECK_EQ(v.bar.h, 12);
	CHECK(v.bar.x + v.bar.w < v.number.x);
	CHECK_EQ(volumeX(v.bar, 0, 150), v.bar.x);
	CHECK_EQ(volumeX(v.bar, 150, 150), v.bar.x + v.bar.w);
	CHECK_EQ(v.tickX, volumeX(v.bar, 100, 150));
	CHECK_EQ(volumeBar({16, 300, 608, 24}, 100).tickX, -1);
	CHECK_EQ(volumeZone(100), 0);
	CHECK_EQ(volumeZone(101), 1);
	CHECK_EQ(volumeZone(120), 1);
	CHECK_EQ(volumeZone(121), 2);
}

static void testKitVariantTile()
{
	using namespace lay;
	// four menu tiles across 608: 146 wide, 84 tall; a second row starts 8 under
	Box a = tileCell({16, 8, 608, 0}, 8, 4, 84, 0), d = tileCell({16, 8, 608, 0}, 8, 4, 84, 3), e = tileCell({16, 8, 608, 0}, 8, 4, 84, 4);
	CHECK_EQ(a.w, 146);
	CHECK_EQ(a.h, 84);
	CHECK_EQ(d.x + d.w, 624);
	CHECK_EQ(e.x, a.x);
	CHECK_EQ(e.y, a.y + 84 + 8);
	CHECK_EQ(tileCell({16, 100, 608, 0}, 3, 3, 56, 1).h, 56);
}

static void testKitVariantCards()
{
	using namespace lay;
	// Home's Recent tile is Music's album tile: the square picture, the title and the note under it, all inside
	AlbumTile r = albumTile({16, 282, RECENT_W, RECENT_H});
	CHECK_EQ(r.cover.w, r.cover.h);
	CHECK_EQ(r.cover.w, ALBUM_ART);
	CHECK(r.cover.y + r.cover.h <= r.title.y);
	CHECK_EQ(r.artist.y + r.artist.h, r.box.y + r.box.h);
	ContinueCard c = continueCard({16, 166, 608, CONTINUE_H});
	CHECK_EQ(c.pic.w, c.pic.h);	// square
	CHECK_EQ(c.pic.h, 84);
	CHECK_EQ(c.key.w, 118);
	CHECK_EQ(c.key.h, 52);
	CHECK(c.pic.x + c.pic.w < c.title.x);
	CHECK(c.title.x + c.title.w <= c.key.x);
	CHECK(c.bar.y + c.bar.h <= c.box.y + c.box.h);
	CHECK(!overlaps(c.pic, c.key));
}

static void testKitVariantEmpty()
{
	using namespace lay;
	Box page{0, 54, 640, 396};
	EmptyState e = emptyState(page, 2, 2);
	CHECK_EQ(e.icon.w, 54);
	CHECK_EQ(e.key[0].w, 200);
	CHECK_EQ(e.key[0].h, 56);
	CHECK(!overlaps(e.key[0], e.key[1]));
	CHECK_EQ(e.key[0].x + 200 + 12, e.key[1].x);
	// centred: the keys' middle is the page's
	CHECK_EQ((e.key[0].x + e.key[1].x + e.key[1].w) / 2, 320);
	CHECK(e.title.w <= 400 && e.lines.w <= 400);
	// the whole stack sits inside the page, centred in it
	int top = e.icon.y - page.y, bottom = page.y + page.h - (e.key[0].y + e.key[0].h);
	CHECK(std::abs(top - bottom) <= 1);
	CHECK_EQ(emptyState(page, 1, 1).key[0].x, 220);
	CHECK_EQ(emptyState(page, 1, 0).keys, 0);
}

static void testKitVariantNotice()
{
	using namespace lay;
	Notice a = notice({16, 100, 608, 0}, false, false, 0);
	CHECK_EQ(a.row.h, 52);
	Notice b = notice({16, 100, 608, 0}, true, true, 0);
	CHECK_EQ(b.row.h, 52);
	CHECK_EQ(b.bar.h, 5);
	CHECK(b.bar.y + b.bar.h <= b.row.y + b.row.h);
	CHECK(b.text.y + b.text.h <= b.second.y);
	CHECK(b.second.y + b.second.h <= b.bar.y);
	Notice c = notice({16, 100, 608, 0}, true, false, 100);
	CHECK_EQ(c.row.h, 60);
	CHECK_EQ(c.key.h, 44);
	CHECK(c.key.hit(c.key.x, c.key.y) && c.row.hit(c.key.x + c.key.w - 1, c.key.y + c.key.h - 1));
	CHECK(c.text.x + c.text.w <= c.key.x);
	CHECK_EQ(notice({16, 100, 608, 0}, false, false, 100).row.h, 52);
}

static void testKitVariantBars()
{
	using namespace lay;
	Box k[4];
	selectBar(k);
	for (int i = 0; i < 4; i++)
	{
		CHECK_EQ(k[i].h, 56);
		CHECK(insidePanel(k[i]));
		CHECK(k[i].y + k[i].h <= 480 - HINTS_H);
	}
	CHECK_EQ(k[3].x + k[3].w, 624);
	CHECK(!overlaps(k[0], k[1]));
	ClipBar c = clipBar();
	CHECK_EQ(c.box.h, 60);
	CHECK_EQ(c.key[0].h, 46);
	CHECK(!overlaps(c.key[0], c.key[1]));
	CHECK(c.key[1].x + c.key[1].w <= c.box.x + c.box.w);
	CHECK(c.text.x + c.text.w <= c.key[0].x);
	CHECK(c.key[0].y >= c.box.y && c.key[0].y + c.key[0].h <= c.box.y + c.box.h);
}

// ---- the list and page pieces (kitlayout.h's 2026-11-19 block): a page's line, Search's field and result row,
// a Music/Videos row and a Books cover tile ----
static void testControlSheet()
{
	using namespace lay;
	// the Brightness sheet's rows: two bars, the switch, a bar, the filters: stacked GAP apart inside the sheet, above
	// the hint bar; a bar's track and a choice's area lie in their rows, and every row is a touch target of 44 or more
	ControlSheet c = controlSheet({LC_SLIDER, LC_SLIDER, LC_SWITCH, LC_SLIDER, LC_CHOICE});
	CHECK_EQ((int)c.row.size(), 5);
	CHECK_EQ(c.row[0].y, c.sheet.bodyY + 4);
	for (size_t i = 0; i < c.row.size(); i++)
	{
		CHECK(c.row[i].h >= 44);
		CHECK(c.row[i].y + c.row[i].h <= c.sheet.hints.y);
		if (i) CHECK_EQ(c.row[i].y, c.row[i - 1].y + c.row[i - 1].h + GAP);
	}
	CHECK(c.track[0].w > 0 && c.track[2].w == 0 && c.seg[4].w > 0 && c.seg[0].w == 0);
	CHECK(c.track[0].y >= c.row[0].y && c.track[0].y + c.track[0].h <= c.row[0].y + c.row[0].h);
	CHECK(c.seg[4].y + c.seg[4].h <= c.row[4].y + c.row[4].h);
	CHECK(c.sheet.box.y >= PANEL_H - SHEET_MAX);
}

static void testKitLayoutLists()
{
	{
		// section headings: rows <-> items, keys and taps never on a heading
		lay::Sections sc;
		sc.items = 4;
		sc.before = {2};	// a heading between item 1 and item 2
		CHECK_EQ(sc.rows(), 5);
		CHECK_EQ(sc.headRow(0), 2);
		CHECK_EQ(sc.isHead(2), true);
		CHECK_EQ(sc.item(2), -1);
		CHECK_EQ(sc.item(3), 2);
		CHECK_EQ(sc.item(5), -1);
		CHECK_EQ(sc.row(1), 1);
		CHECK_EQ(sc.row(2), 3);
		CHECK_EQ(sc.step(1, 1, false), 3);
		CHECK_EQ(sc.step(3, -1, false), 1);
		CHECK_EQ(sc.step(4, 1, true), 0);
		CHECK_EQ(sc.step(4, 1, false), 4);
		lay::Sections first;
		first.items = 2;
		first.before = {0, 2};	// a heading first, and one after the last
		CHECK_EQ(first.row(0), 1);
		CHECK_EQ(first.step(1, -1, true), 2);
		CHECK_EQ(first.step(1, -1, false), 1);
		CHECK_EQ(first.isHead(3), true);
		CHECK_EQ(first.item(3), -1);
	}
	using namespace lay;
	// the page's line: 22 tall, the note at the right margin, the line 8 before it
	SectionLine sl = sectionLine({16, 100, 608, LINE_H}, true);
	CHECK_EQ(sl.line.x, 16);
	CHECK_EQ(sl.line.y, 100);
	CHECK_EQ(sl.line.h, LINE_H);
	CHECK_EQ(sl.note.x + sl.note.w, 624);
	CHECK_EQ(sl.line.x + sl.line.w + 8, sl.note.x);
	CHECK_EQ(sectionLine({16, 100, 608, LINE_H}, false).note.w, 0);

	// Search's field: 48 tall, the magnifier inside at the left, the cap 12 from the right edge, the text between
	SearchField f = searchField({16, 44, 608, SEARCH_FIELD_H});
	CHECK_EQ(f.box.h, 48);
	CHECK_EQ(f.box.w, 608);
	CHECK_EQ(f.icon.x, 16 + SEARCH_FIELD_PAD);
	CHECK_EQ(f.cap.x + f.cap.w, 16 + 608 - SEARCH_FIELD_PAD);
	CHECK(f.text.x >= f.icon.x + f.icon.w);
	CHECK(f.text.x + f.text.w + 8 <= f.cap.x);

	// a result row: 50 tall; the icon, the name, then the note at the right; all inside the row
	ResultRow r = resultRow({16, 100, 608, RESULT_ROW_H});
	CHECK_EQ(r.row.h, 50);
	CHECK(insidePanel(r.row));
	CHECK(r.name.x > r.icon.x + r.icon.w);
	CHECK(r.name.x + r.name.w <= r.note.x);
	CHECK_EQ(r.note.x + r.note.w, 612);

	// a Music/Videos row: 60 tall, its 30-square art inside, the two lines starting after it
	MediaRow m = mediaRow({16, 100, 608, MEDIA_ROW_H});
	CHECK_EQ(m.row.h, 60);
	CHECK_EQ(m.art.w, 30);
	CHECK_EQ(m.art.h, 30);
	CHECK(m.art.x >= m.row.x && m.art.y >= m.row.y);
	CHECK(m.art.y + m.art.h <= m.row.y + m.row.h);
	CHECK(m.name.x > m.art.x + m.art.w);
	CHECK(m.second.y > m.name.y);
	CHECK_EQ(m.right, 612);

	// a Books cover: 96 x 136, the title under it, the bar and its percent under that, all inside the tile
	CoverTile c = coverTile({16, 100, COVER_W, COVER_CELL_H}, true, true);
	CHECK_EQ(c.cover.w, COVER_W);
	CHECK_EQ(c.cover.h, COVER_H);
	CHECK_EQ(c.cover.x, 16);
	CHECK(c.title.y >= c.cover.y + c.cover.h);
	CHECK(c.bar.y > c.title.y);
	CHECK_EQ(c.bar.h, COVER_BAR_H);
	CHECK_EQ(c.percent.x + c.percent.w, 16 + COVER_W);
	CHECK(c.percent.y + c.percent.h <= 100 + COVER_CELL_H);
	CoverTile p = coverTile({16, 100, COVER_W, COVER_CELL_H}, false, false);
	CHECK_EQ(p.title.h, 0);
	CHECK_EQ(p.bar.h, 0);
	CHECK_EQ(p.percent.w, 0);

	// a shelf: five covers across 96 wide, 14 apart, in 96 + 14 columns; a second row 14 under
	std::vector<Box> one = coverCells({90, 100, 538, COVER_CELL_H}, 5, 5, COVER_CELL_H);
	CHECK_EQ((int)one.size(), 5);
	CHECK_EQ(one[1].x, one[0].x + COVER_W + COVER_GAP);
	CHECK_EQ(one[3].y, one[0].y);
	CHECK(one[4].x + one[4].w <= 628);
	CHECK(insidePanel(one[4]));
	std::vector<Box> two = coverCells({16, 100, 608, COVER_CELL_H}, 7, 5, COVER_CELL_H);
	CHECK_EQ((int)two.size(), 7);
	CHECK_EQ(two[5].x, two[0].x);
	CHECK_EQ(two[5].y, two[0].y + COVER_CELL_H + COVER_GAP);
	for (auto& b : two) CHECK(insidePanel(b));
}

// ---- the Music, Videos, Books and Search pieces (kitlayout.h's 2026-11-19 second block): an album cell and its
// grid, an artist's row, Music's head, a video's and a folder's row, the Books shelf, Search's page ----
static void testKitLayoutPages()
{
	using namespace lay;
	// an album: 96-square art, the name and artist under it, the now-playing mark 8 inside the art's top right
	AlbumTile a = albumTile({16, 100, ALBUM_ART, ALBUM_CELL_H});
	CHECK_EQ(a.cover.w, 96);
	CHECK_EQ(a.cover.h, 96);
	CHECK(a.title.y >= a.cover.y + a.cover.h);
	CHECK(a.artist.y >= a.title.y + a.title.h);
	CHECK_EQ(a.mark.w, ALBUM_MARK);
	CHECK_EQ(a.mark.x + a.mark.w, a.cover.x + a.cover.w - ALBUM_MARK_INSET);
	CHECK_EQ(a.mark.y, a.cover.y + ALBUM_MARK_INSET);
	CHECK(a.artist.y + a.artist.h <= a.box.y + a.box.h);
	// the grid: five across 96 wide 14 apart, rows ALBUM_CELL_H tall 12 apart; a scrolled row lies above the area
	AlbumGrid g = albumGrid({16, 100, 608, 320}, 12);
	CHECK_EQ(g.cols, 5);
	CHECK_EQ(g.rows, 3);
	CHECK_EQ((int)g.cell.size(), 12);
	CHECK_EQ(g.cell[1].x, g.cell[0].x + ALBUM_ART + ALBUM_COL_GAP);
	CHECK_EQ(g.cell[4].x + g.cell[4].w, 16 + 5 * ALBUM_ART + 4 * ALBUM_COL_GAP);
	CHECK_EQ(g.cell[5].y, g.cell[0].y + ALBUM_CELL_H + ALBUM_ROW_GAP);
	// grown covers (Console UI's body): five fill the width, square, the cell's height follows; with the rail the
	// width is under five covers' and they stay ALBUM_ART
	CHECK_EQ(albumArtFor(530, 5), ALBUM_ART);
	CHECK_EQ(albumArtFor(608, 5), (608 - 4 * ALBUM_COL_GAP) / 5);
	{
		int art = albumArtFor(608, 5);
		AlbumGrid big = albumGrid({16, 100, 608, 400}, 5, 0, 5, art);
		CHECK(big.cell[4].x + big.cell[4].w <= 16 + 608);
		CHECK(big.cell[4].x + big.cell[4].w > 16 + 608 - 5);
		AlbumTile t = albumTile(big.cell[0]);
		CHECK_EQ(t.cover.w, art);
		CHECK_EQ(t.cover.h, art);
		CHECK_EQ(t.artist.y + t.artist.h, big.cell[0].y + albumCellH(art));
	}
	CHECK(g.cell[4].y + g.cell[4].h <= 420);
	CHECK_EQ(g.first, 0);
	CHECK_EQ(g.shown, 2);
	AlbumGrid sc = albumGrid({16, 100, 608, 320}, 12, 1);
	CHECK_EQ(sc.first, 1);
	CHECK_EQ(sc.cell[0].y, 100 - (ALBUM_CELL_H + ALBUM_ROW_GAP));
	CHECK_EQ(sc.cell[5].y, 100);
	CHECK_EQ(sc.rowBox(0).y, 100 - (ALBUM_CELL_H + ALBUM_ROW_GAP));
	CHECK_EQ(sc.rowBox(0).h, ALBUM_CELL_H);
	CHECK_EQ(albumGrid({16, 100, 608, 320}, 12, 99).first, 1);	// the last whole window
	CHECK_EQ(albumGrid({16, 100, 608, 320}, 0).rows, 0);

	// an artist: a 40 disc, the name, its line under it, the chevron at the row's right
	ArtistRow ar = artistRow({16, 100, 608, ARTIST_ROW_H});
	CHECK_EQ(ar.row.h, 60);
	CHECK_EQ(ar.art.w, 40);
	CHECK_EQ(ar.art.h, 40);
	CHECK_EQ(ar.art.y, 110);
	CHECK(ar.name.x > ar.art.x + ar.art.w);
	CHECK(ar.second.y > ar.name.y);
	CHECK(ar.second.y + ar.second.h <= ar.row.y + ar.row.h);
	CHECK(ar.chevronX <= ar.right && ar.chevronX >= ar.right - 14);

	// Music's head: the chips' 44 strip at the body's top (the from-line is the header's crumb, not a body line)
	MusicHeader mh = musicHeader({90, 60, 538, 300}, {84, 82, 96});
	CHECK_EQ(mh.strip.y, 60);
	CHECK_EQ(mh.strip.h, CHIP_STRIP);
	CHECK_EQ((int)mh.chips.chip.size(), 3);
	CHECK(mh.chips.chip[0].y >= mh.strip.y && mh.chips.chip[0].y + mh.chips.chip[0].h <= mh.strip.y + mh.strip.h);
	CHECK_EQ(mh.random.w, 0);	// not asked for
	// Play random's key: at the strip's right end, clear of the last chip by a gap or more, whatever the counts
	// (the handheld's inner box, 538 wide; four chips, the widths 4- and 5-digit counts give and wider)
	for (int grow = 0; grow <= 80; grow += 4)
	{
		Box in{90, 60, 538, 300};
		MusicHeader r = musicHeader(in, {118 + grow, 116 + grow, 126 + grow, 80}, true);
		const Box& last = r.chips.chip.back();
		if (r.random.w == 0) { CHECK(last.x + last.w + CHIP_GAP + MUSIC_RANDOM_W > in.x + in.w); continue; }
		CHECK_EQ(r.random.w, MUSIC_RANDOM_W);
		CHECK_EQ(r.random.x + r.random.w, in.x + in.w);
		CHECK(r.random.x >= last.x + last.w + CHIP_GAP);
		CHECK(r.random.y >= r.strip.y && r.random.y + r.random.h <= r.strip.y + r.strip.h);
		for (const Box& hit : r.chips.hit) CHECK(hit.x + hit.w <= r.random.x || hit.x >= r.random.x + r.random.w);
	}
	CHECK(musicHeader({90, 60, 538, 300}, {118, 116, 126, 80}, true).random.w > 0);	// 4-digit counts: it shows

	// a video: a 64 x 36 (16:9) thumb, the title, the length at the right, the second line, the bar at the foot
	VideoRow v = videoRow({16, 100, 608, VIDEO_ROW_H});
	CHECK_EQ(v.row.h, 60);
	CHECK_EQ(v.thumb.w, 64);
	CHECK_EQ(v.thumb.h, 36);
	CHECK_EQ(v.thumb.y, 112);
	CHECK(v.name.x > v.thumb.x + v.thumb.w);
	CHECK_EQ(v.note.x + v.note.w, 612);
	CHECK(v.second.y > v.name.y);
	CHECK_EQ(v.bar.h, VIDEO_BAR_H);
	CHECK_EQ(v.bar.x, v.name.x);
	CHECK(v.bar.y + v.bar.h <= v.row.y + v.row.h);
	CHECK_EQ(v.right, 612);

	// a folder row: the 44 tile, the name and counts, a chevron
	FolderRow fr = folderRow({16, 160, 608, FOLDER_ROW_H});
	CHECK_EQ(fr.tile.w, 44);
	CHECK_EQ(fr.tile.h, 44);
	CHECK(fr.name.x > fr.tile.x + fr.tile.w);
	CHECK(fr.second.y > fr.name.y);
	CHECK_EQ(fr.chevron.x + fr.chevron.w, 612);

	// the Books shelf: Reading now (title and progress cells) then the shelf (title cells); one shelf row fits
	BooksShelf b = booksShelf({16, 4, 608, 440}, 5, 10);
	CHECK_EQ((int)b.reading.size(), 5);
	CHECK_EQ(b.readingHead.y, 4);
	CHECK_EQ(b.reading[0].y, 4 + LINE_H + SHELF_HEAD_GAP);
	CHECK_EQ(b.reading[0].h, COVER_CELL_H);
	CHECK_EQ(b.reading[1].x, b.reading[0].x + COVER_W + COVER_GAP);
	CHECK_EQ(b.shelfHead.y, b.reading[0].y + COVER_CELL_H + SHELF_GROUP_GAP);
	CHECK_EQ((int)b.shelf.size(), 10);
	CHECK_EQ(b.shelf[0].h, SHELF_CELL_H);
	CHECK_EQ(b.shelf[0].y, b.shelfHead.y + LINE_H + SHELF_HEAD_GAP);
	CHECK_EQ(b.shelf[5].y, b.shelf[0].y + SHELF_CELL_H + COVER_GAP);
	CHECK_EQ(b.shown, 1);
	CHECK_EQ(b.rows, 2);
	CHECK_EQ(b.first, 0);
	CHECK_EQ(booksShelf({16, 4, 608, 440}, 5, 10, 9).first, 1);
	CHECK_EQ((int)booksShelf({16, 4, 608, 440}, 3, 0).reading.size(), 3);
	// the shell's own body (the rail at the left, the hints at the foot): with the strip shown, less than a
	// shelf cell's height is left — one row is laid all the same, so the heading always has books under it
	BooksShelf real = booksShelf({90, 60, 538, 390}, 5, 12);
	CHECK(real.shelfGrid.h < SHELF_CELL_H);
	CHECK_EQ(real.shown, 1);
	CHECK_EQ((int)real.shelf.size(), 12);
	CHECK(real.shelf[0].y + real.shelf[0].h > real.shelfGrid.y + real.shelfGrid.h);	// it hangs over the foot

	// Books as two tabs: the strip at the body's top, the grid SP8 under it to the foot; Reading now's cells carry
	// the bar; the first tab is Reading now only with a book in progress
	BooksTabs bt = booksTabs({90, 60, 538, 390}, {120, 80}, 19, true);
	CHECK_EQ((int)bt.page.strip.tab.size(), 2);
	CHECK_EQ(bt.page.strip.tab[0].y, 60);
	CHECK_EQ(bt.page.content.y, 60 + TAB_H + SP8);
	CHECK_EQ(bt.page.content.y + bt.page.content.h, 60 + 390);
	CHECK(bt.page.strip.tab[1].x > bt.page.strip.tab[0].x + bt.page.strip.tab[0].w);
	CHECK_EQ(bt.cellH, COVER_CELL_H);
	CHECK_EQ(bt.pitch, COVER_CELL_H + COVER_GAP);
	CHECK_EQ(booksTabs({90, 60, 538, 390}, {120, 80}, 19, false).cellH, SHELF_CELL_H);
	CHECK(bt.page.content.h >= bt.cellH);	// a whole row fits under the tabs
	CHECK_EQ((int)booksFirstTab(0), (int)BOOKS_SHELF);
	CHECK_EQ((int)booksFirstTab(2), (int)BOOKS_READING);

	// Search: the field 48, a heading and its rows, then Recent searches and Clear; an empty group is left out
	SearchPage p = searchPage({16, 4, 608, 440}, {1, 1}, 2);
	CHECK_EQ(p.field.y, 4);
	CHECK_EQ(p.field.h, SEARCH_FIELD_H);
	CHECK_EQ((int)p.group.size(), 2);
	CHECK_EQ(p.group[0].head.y, 4 + SEARCH_FIELD_H + SEARCH_GROUP_GAP);
	CHECK_EQ(p.group[0].firstRow, 0);
	CHECK_EQ(p.group[0].rows, 1);
	CHECK_EQ((int)p.row.size(), 2);
	CHECK_EQ(p.row[0].y, p.group[0].head.y + LINE_H + SEARCH_HEAD_GAP);
	CHECK_EQ(p.row[0].h, RESULT_ROW_H);
	CHECK_EQ(p.group[1].head.y, p.row[0].y + RESULT_ROW_H + SEARCH_GROUP_GAP);
	CHECK_EQ(p.group[1].firstRow, 1);
	CHECK_EQ(p.recentHead.y, p.row[1].y + RESULT_ROW_H + SEARCH_GROUP_GAP);
	CHECK_EQ((int)p.recent.size(), 2);
	CHECK_EQ(p.recent[0].y, p.recentHead.y + LINE_H + SEARCH_HEAD_GAP);
	CHECK_EQ(p.clear.y, p.recent[1].y + SEARCH_RECENT_H + SEARCH_CLEAR_GAP);
	CHECK_EQ(p.clear.h, SEARCH_CLEAR_H);
	CHECK(p.clear.y + p.clear.h <= 444);
	CHECK_EQ(searchPage({16, 4, 608, 440}, {0, 2}, 0).group.size(), 1);
	CHECK_EQ(searchPage({16, 4, 608, 440}, {0}, 0, false).clear.w, 0);

	// Search's results under their kind tabs (All / Music / Videos / Books): the field, the strip under it with the
	// L / R caps at its ends, the list to the body's foot; a notice row between them while the index reads; no
	// strip over Recent searches
	{
		Box body{lay::shell().body.x + 16, lay::shell().body.y + 4, lay::shell().body.w - 32, lay::shell().body.h - 8};
		std::vector<int> widths{64, 80, 84, 76};
		SearchResults r = searchResults(body, widths, TAB_CAP, true, false);
		CHECK_EQ(r.field.y, body.y);
		CHECK_EQ(r.field.h, SEARCH_FIELD_H);
		CHECK_EQ((int)r.strip.tab.size(), 4);
		CHECK_EQ(r.strip.tab[0].y, body.y + SEARCH_FIELD_H + SP6);
		CHECK_EQ(r.strip.tab[0].h, TAB_H);	// a touch target
		CHECK_EQ(r.strip.left.x, body.x);
		for (size_t i = 0; i < r.strip.tab.size(); i++)
		{
			CHECK_EQ(r.strip.tab[i].w, widths[i]);
			if (i) CHECK_EQ(r.strip.tab[i].x, r.strip.tab[i - 1].x + r.strip.tab[i - 1].w + TAB_GAP);
			CHECK_EQ(tabAt(r.strip, r.strip.tab[i].x + 2, r.strip.tab[i].y + 2), (int)i);
		}
		CHECK(r.strip.right.x + r.strip.right.w <= body.x + body.w);	// the four tabs and both caps fit the shell's body
		CHECK_EQ(tabAt(r.strip, r.strip.tab[0].x + r.strip.tab[0].w + 2, r.strip.tab[0].y + 2), -1);	// the gap: neither
		CHECK_EQ(r.notice.w, 0);
		CHECK_EQ(r.list.y, r.strip.tab[0].y + TAB_H + SP4);
		CHECK_EQ(r.list.y + r.list.h, body.y + body.h);
		CHECK(r.list.h >= 4 * RESULT_ROW_H);
		SearchResults n = searchResults(body, widths, TAB_CAP, true, true);
		CHECK_EQ(n.notice.y, n.strip.tab[0].y + TAB_H + SP6);
		CHECK_EQ(n.list.y, n.notice.y + n.notice.h + SP4);
		CHECK(!overlaps(n.notice, n.list));
		SearchResults recent = searchResults(body, {}, TAB_CAP, false, false);
		CHECK_EQ((int)recent.strip.tab.size(), 0);
		CHECK_EQ(recent.list.y, body.y + SEARCH_FIELD_H + SP4);
	}

	// Search's sections (the rows a tab lists): under All every section that found something, three of each and a
	// "See all" row when others found too (a lone one is listed whole, and four are not cut for one row saved); a
	// kind's own tab lists its sections whole, the containers first
	{
		int counts[SEARCH_SECS] = {};
		counts[SS_ARTISTS] = 1;
		counts[SS_ALBUMS] = 9;
		counts[SS_SONGS] = 4;
		counts[SS_VIDEO_FOLDERS] = 2;
		counts[SS_BOOKS] = 5;
		std::vector<SearchSecRows> all = searchSections(counts, 0);
		CHECK_EQ((int)all.size(), 5);
		CHECK_EQ(all[0].sec, (int)SS_ARTISTS);
		CHECK_EQ(all[1].sec, (int)SS_ALBUMS);
		CHECK_EQ(all[1].shown, SEARCH_ALL_CAP);
		CHECK_EQ(all[1].more, true);
		CHECK_EQ(all[2].sec, (int)SS_SONGS);
		CHECK_EQ(all[2].shown, 4);		// four: all of them, not three and a row
		CHECK_EQ(all[2].more, false);
		CHECK_EQ(all[4].shown, SEARCH_ALL_CAP);
		for (auto& s : all) CHECK_EQ(s.head, true);
		std::vector<SearchSecRows> music = searchSections(counts, 1);
		CHECK_EQ((int)music.size(), 3);
		CHECK_EQ(music[1].shown, 9);
		CHECK_EQ(music[1].more, false);
		CHECK_EQ(music[1].head, true);
		std::vector<SearchSecRows> books = searchSections(counts, 3);
		CHECK_EQ((int)books.size(), 1);
		CHECK_EQ(books[0].head, false);	// one kind of thing: the tab says it
		CHECK_EQ(books[0].shown, 5);
		// one section alone under All: whole
		int lone[SEARCH_SECS] = {};
		lone[SS_SONGS] = 40;
		std::vector<SearchSecRows> one = searchSections(lone, 0);
		CHECK_EQ((int)one.size(), 1);
		CHECK_EQ(one[0].shown, 40);
		CHECK_EQ(one[0].more, false);
		CHECK_EQ(searchSecTab(SS_MUSIC_FOLDERS), 1);
		CHECK_EQ(searchSecTab(SS_VIDEO_FOLDERS), 2);
		CHECK_EQ(searchSecTab(SS_BOOKS), 3);
	}
}

// ---- the library's pages (kitlayout.h's 2026-11-19 third block): an album's and an artist's page head, the
// album's track row, the Playlists page's row ----
static void testKitLayoutLibrary()
{
	using namespace lay;
	// the page head: the art 120 square at the body's top left, the title and its lines beside it, the keys
	// under them (Add 64 at the right), the content from under the keys to the body's foot
	PageHead h = pageHead({16, 0, 608, 450}, 2, 3);
	CHECK_EQ(h.lines, 2);
	CHECK_EQ(h.keys, 3);
	CHECK_EQ(h.art.w, PAGEHEAD_ART);
	CHECK_EQ(h.art.h, PAGEHEAD_ART);
	CHECK_EQ(h.title.x, 16 + PAGEHEAD_ART + SP12);
	CHECK_EQ(h.title.h, PAGEHEAD_TITLE_H);
	CHECK(h.line[0].y > h.title.y);
	CHECK(h.line[1].y >= h.line[0].y + h.line[0].h);
	CHECK(h.line[1].y + h.line[1].h <= h.art.y + h.art.h);
	CHECK_EQ(h.key[0].y, PAGEHEAD_ART + SP8);
	CHECK_EQ(h.key[0].h, PL_KEYS_H);
	CHECK_EQ(h.key[2].w, PL_ADD_W);
	CHECK_EQ(h.key[2].x + h.key[2].w, 624);
	// Play and Shuffle share what is left of the Add key equally, the odd unit to the last (lay::cell's rule)
	CHECK_EQ(h.key[0].x, 16);
	CHECK_EQ(h.key[1].x, h.key[0].x + h.key[0].w + SP8);
	CHECK_EQ(h.key[1].x + h.key[1].w, h.key[2].x - SP8);
	CHECK(h.key[1].w >= h.key[0].w);
	CHECK(h.key[1].w - h.key[0].w <= 1);
	CHECK(h.key[0].w >= 44);
	for (auto* b : {&h.art, &h.title, &h.line[0], &h.line[1], &h.key[0], &h.key[1], &h.key[2]})
		CHECK(insidePanel(*b));
	CHECK_EQ(h.content.y, PAGEHEAD_ART + SP8 + PL_KEYS_H + SP6);
	CHECK_EQ(h.content.y + h.content.h, 450);
	// an artist's: one line, and Liked's page has no Add key (Play and Shuffle halve the width)
	PageHead artist = pageHead({90, 54, 538, 396}, 1, 3);
	CHECK_EQ(artist.line[1].h, 0);
	CHECK_EQ(artist.key[2].x + artist.key[2].w, 90 + 538);
	PageHead liked = pageHead({16, 0, 608, 450}, 1, 2);
	CHECK_EQ(liked.keys, 2);
	CHECK_EQ(liked.key[1].x + liked.key[1].w, 624);
	CHECK_EQ(liked.key[0].w, liked.key[1].w);
	CHECK_EQ(pageHead({16, 0, 608, 450}, 2, 0).key[0].w, 0);

	// a track row: the number's 20-wide slot 12 inside the row, the name after it, the right end 12 inside
	TrackRow t = trackRow({16, 190, 608, TRACK_ROW_H});
	CHECK_EQ(t.row.h, TRACK_ROW_H);
	CHECK_EQ(t.number.x, 16 + SP12);
	CHECK_EQ(t.number.w, 20);
	CHECK(t.name.x >= t.number.x + 20);
	CHECK(t.name.x + t.name.w <= t.right);
	CHECK_EQ(t.right, 612);
	CHECK(insidePanel(t.row));

	// a Playlists row: 46 tall (a sheet's row), the icon's slot, the name after it, the counts at the right
	PlaylistRow p = playlistRow({16, 84, 608, PLAYLIST_ROW_H});
	CHECK_EQ(p.row.h, PLAYLIST_ROW_H);
	CHECK_EQ(p.icon.w, 20);
	CHECK_EQ(p.icon.h, 20);
	CHECK(p.icon.y >= p.row.y);
	CHECK(p.icon.y + p.icon.h <= p.row.y + p.row.h);
	CHECK(p.name.x > p.icon.x + p.icon.w);
	CHECK_EQ(p.right, 612);
	CHECK(insidePanel(p.row));
}

// ---- kit-new's layouts (kitlayout.h's kit-new block): one named test each ----
static bool kitInside(lay::Box b, int w, int h) { return b.x >= 0 && b.y >= 0 && b.x + b.w <= w && b.y + b.h <= h; }
static bool kitApart(lay::Box a, lay::Box b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; }
static void testKitLayout()
{
	{	// the shell: the body 6 under the header, between it and the hints (no bar at the foot any more: it runs to
		// the hint bar, as Home always did)
		lay::Shell s = lay::shell();
		CHECK(s.body.x == lay::RAIL_W && s.body.x + s.body.w == lay::PANEL_W);
		CHECK_EQ(s.body.y, s.header.y + s.header.h + 6);
		CHECK_EQ(s.body.y + s.body.h, s.hints.y);
	}

	using namespace lay;
	// a row's cells end on the area's right edge whatever the division leaves (five across 608: 115 x 4 + 116)
	Box area{16, 338, 608, 52};
	int widths5[5] = {115, 115, 115, 115, 116};
	for (int i = 0; i < 5; i++)
	{
		Box c = cell(area, 5, 8, i);
		CHECK_EQ(c.w, widths5[i]);
		CHECK_EQ(c.y, 338);
		CHECK_EQ(c.h, 52);
		if (i) CHECK_EQ(c.x, cell(area, 5, 8, i - 1).x + cell(area, 5, 8, i - 1).w + 8);
	}
	CHECK_EQ(cell(area, 5, 8, 0).x, 16);
	CHECK_EQ(cell(area, 5, 8, 4).x + cell(area, 5, 8, 4).w, 624);
	CHECK_EQ(cell(area, 4, 8, 0).w, 146);
	CHECK_EQ(cell(area, 4, 8, 3).x + cell(area, 4, 8, 3).w, 624);
	CHECK_EQ(cell({0, 0, 100, 10}, 3, 2, 0).w, 32);	// 96 / 3
	CHECK_EQ(cell({0, 0, 101, 10}, 3, 2, 2).w, 33);	// the spare unit goes to the last
	CHECK_EQ(cell({0, 0, 101, 10}, 3, 2, 2).x + 33, 101);
	CHECK_EQ(cell({0, 0, 102, 10}, 3, 2, 1).w, 33);	// two spare: the last two
	CHECK_EQ(cell({0, 0, 102, 10}, 3, 2, 2).x + 33, 102);
	// the transport: four of 100 and the play key 176
	int tw[5] = {100, 100, 176, 100, 100}, tx = 16;
	for (int i = 0; i < 5; i++)
	{
		Box c = transportCell({16, 188, 608, 76}, i);
		CHECK_EQ(c.x, tx);
		CHECK_EQ(c.w, tw[i]);
		tx += tw[i] + 8;
	}
	// (a width that four sides don't divide: the play key takes what's left, the row still ends on the edge)
	CHECK_EQ(transportCell({0, 0, 610, 76}, 4).x + transportCell({0, 0, 610, 76}, 4).w, 610);
	CHECK_EQ(transportCell({0, 0, 610, 76}, 2).w, 178);

	// the bar: the knob centred on the share; a notch a chapter but the first, none too close, none past 100 chapters
	Box track{16, 138, 608, 14};
	CHECK_EQ(barKnob(track, 0).x, 12);
	CHECK_EQ(barKnob(track, 1).x + 4, 624);
	CHECK_EQ(barKnob(track, 0.5).y, 133);
	CHECK_EQ(barKnob(track, 0.5).h, 24);
	CHECK_EQ(barKnob(track, 2).x, barKnob(track, 1).x);
	auto marks = barMarks(track, 90, {0, 12, 30, 48});
	CHECK_EQ(marks.size(), (size_t)3);
	CHECK_EQ(marks[0], 16 + (int)(608 * 12.0 / 90));
	CHECK_EQ(barMarks(track, 90, {0, 30, 30.2, 30.4, 60}).size(), (size_t)2);	// 2 units apart: one notch
	CHECK_EQ(barMarks(track, 0, {0, 12}).size(), (size_t)0);
	CHECK_EQ(barMarks(track, 90, {0, 95}).size(), (size_t)0);	// past the end: none
	std::vector<double> many;
	for (int i = 0; i < 101; i++) many.push_back(i);
	CHECK_EQ(barMarks(track, 200, many).size(), (size_t)0);
	many.pop_back();
	CHECK(barMarks(track, 200, many).size() > 40);	// (a hundred fit: one each 6 units at the closest)

	// a centred row of hints: 16 apart while they fit, closer when they don't, never left of the edge
	auto xs = spread({100, 50}, 16, 8, 632);
	CHECK_EQ(xs[0], 8 + (624 - 166) / 2);
	CHECK_EQ(xs[1], xs[0] + 116);
	xs = spread({300, 300, 20}, 16, 8, 632);
	CHECK_EQ(xs[0], 8);
	CHECK_EQ(xs[1], 314);	// (the gap never under minGap, 6: the row then runs past the right edge, cut by who draws it)
	xs = spread({300, 300, 20}, 16, 8, 632, 2);
	CHECK_EQ(xs[2] + 20, 632);
	CHECK_EQ(spread({}, 16, 8, 632).size(), (size_t)0);

	// tabs: 44 tall in a 54-tall header, the caps at both ends, 6 apart
	Tabs strip = tabs({16, 60, 608, 54}, {80, 100});
	CHECK_EQ(strip.tab.size(), (size_t)2);
	CHECK_EQ(strip.tab[0].x, 16 + 19 + 6);
	CHECK_EQ(strip.tab[0].y + strip.tab[0].h, 60 + 5 + 44);
	CHECK_EQ(strip.tab[0].h, 44);
	CHECK_EQ(strip.tab[1].x, 41 + 80 + 6);
	CHECK_EQ(strip.right.x, 127 + 100 + 6);
	CHECK_EQ(strip.left.y, strip.tab[0].y + (44 - 19) / 2);
	CHECK_EQ(strip.right.y, strip.left.y);
	CHECK_EQ(tabs({0, 0, 100, 44}, {30}).tab[0].x, 25);
	CHECK_EQ(tabs({0, 0, 100, 44}, {}).tab.size(), (size_t)0);
	// wider caps ("L2" / "R2"): the tabs start after them, the right cap after the last tab; never under 19
	Tabs wide = tabs({16, 60, 608, 44}, {80, 100}, 6, 27);
	CHECK_EQ(wide.left.w, 27);
	CHECK_EQ(wide.tab[0].x, 16 + 27 + 6);
	CHECK_EQ(wide.right.x, wide.tab[1].x + 100 + 6);
	CHECK_EQ(wide.right.w, 27);
	CHECK_EQ(tabs({0, 0, 100, 44}, {30}, 6, 5).tab[0].x, 25);
	// a tab page (Manga's four tabs in the shell's body): the strip on the inner body's top, the content 8 under it,
	// to the body's foot; a touch finds the tab it is on, the gaps none
	{
		Shell sh = shell();
		TabPage tp = tabPage(sh.body, {84, 80, 80, 104}, 27);
		// the settings key beside the tabs (Manga): it ends at the inner body's edge, the strip's right cap ends before
		// it, and no tab count the page has (up to 4) overlaps it
		for (int n = 1; n <= 4; n++)
		{
			TabPage kp = tabPage(sh.body, std::vector<int>(n, 84), 27, 110);
			CHECK_EQ(kp.key.x + kp.key.w, kp.inner.x + kp.inner.w);
			CHECK_EQ(kp.key.h, 44);
			CHECK(kp.strip.right.x + kp.strip.right.w <= kp.key.x);
			CHECK(kp.strip.area.x + kp.strip.area.w <= kp.key.x);
			CHECK_EQ(kp.content.y, tp.content.y);
		}
		CHECK_EQ(tp.inner.x, sh.body.x + 12);
		CHECK_EQ(tp.inner.w, sh.body.w - 24);
		CHECK_EQ(tp.strip.tab[0].y, sh.body.y);
		CHECK_EQ(tp.strip.tab[0].h, 44);
		CHECK_EQ(tp.strip.tab[0].x, tp.inner.x + 27 + 6);
		CHECK(tp.strip.right.x + tp.strip.right.w <= tp.inner.x + tp.inner.w);
		CHECK_EQ(tp.content.y, sh.body.y + 44 + 8);
		CHECK_EQ(tp.content.y + tp.content.h, sh.body.y + sh.body.h);
		CHECK_EQ(tabAt(tp.strip, tp.strip.tab[2].x + 1, tp.strip.tab[2].y + 1), 2);
		CHECK_EQ(tabAt(tp.strip, tp.strip.tab[1].x + tp.strip.tab[1].w + 2, tp.strip.tab[1].y + 10), -1);
		CHECK_EQ(tabAt(tp.strip, tp.strip.tab[0].x + 5, tp.content.y + 5), -1);
		// Sources › Available: Search and Filter at the strip's right end, clear of the two tabs and their caps
		// (the widths the handheld's font gives and wider), each a finger tall, apart, inside the strip
		for (int grow = 0; grow <= 160; grow += 8)
		{
			TabPage sp = tabPage(sh.body, {96 + grow, 124 + grow}, 27);
			auto keys = tabKeys(sp, 2);
			int tabsEnd = sp.strip.right.x + sp.strip.right.w;
			if (keys.empty()) { CHECK(tabsEnd + TAB_GAP + 2 * TAB_KEY_W + TAB_GAP > sp.inner.x + sp.inner.w); continue; }
			CHECK_EQ((int)keys.size(), 2);
			CHECK(keys[0].x >= tabsEnd + TAB_GAP);
			CHECK(keys[0].x + keys[0].w + TAB_GAP <= keys[1].x);
			CHECK_EQ(keys[1].x + keys[1].w, sp.inner.x + sp.inner.w);
			for (const Box& kb : keys)
			{
				CHECK_EQ(kb.h, 44);
				CHECK(kb.y >= sp.strip.area.y && kb.y + kb.h <= sp.strip.area.y + sp.strip.area.h);
				CHECK_EQ(tabAt(sp.strip, kb.x + 1, kb.y + 1), -1);
				CHECK_EQ(tabAt(sp.strip, kb.x + kb.w - 1, kb.y + kb.h - 1), -1);
			}
		}
		CHECK_EQ((int)tabKeys(tabPage(sh.body, {96, 124}, 27), 2).size(), 2);	// Available · Repositories: they show
		// the search line: over the rows, Clear a finger's size at its right and off the words, the rows under it
		{
			TabPage sp = tabPage(sh.body, {96, 124}, 27);
			SearchLine sl = searchLine(sp);
			CHECK_EQ(sl.line.y, sp.content.y);
			CHECK(sl.clear.h >= 44 && sl.clear.w >= 44);
			CHECK(sl.text.x + sl.text.w <= sl.clear.x);
			CHECK_EQ(sl.clear.x + sl.clear.w, sp.content.x + sp.content.w);
			CHECK(sl.rows.y >= sl.line.y + sl.line.h);
			CHECK_EQ(sl.rows.y + sl.rows.h, sp.content.y + sp.content.h);
		}
		// Manga's Library under the tabs: five covers across fit the inner width, two rows the content's height
		AlbumGrid cg = coverGrid(tp.content, 12, 0);
		CHECK(cg.cell[4].x + cg.cell[4].w <= tp.content.x + tp.content.w);
		CHECK_EQ(cg.shown, 2);
		CHECK_EQ(cg.cell[5].y, tp.content.y + COVER_GRID_CELL_H + 12);
		CHECK_EQ(coverGrid(tp.content, 12, 9).first, 1);	// (clamped: three rows, two shown)
		CHECK_EQ(coverGrid(tp.content, 12, 1).cell[5].y, tp.content.y);
		// History's rows: 60 tall, 2 apart, five in the content; the list ends at its last row
		RowList rl = rowList(tp.content, 14, 20);
		CHECK_EQ(rl.shown, 5);
		CHECK_EQ(rl.first, 9);
		CHECK_EQ(rl.row[1].y, tp.content.y + 62);
		CHECK_EQ(rl.at(rl.row[2].x + 3, rl.row[2].y + 3), 11);
		CHECK_EQ(rl.at(rl.row[0].x + 3, rl.row[0].y + 61), -1);
		CHECK_EQ(rowList(tp.content, 2, 0).shown, 2);
		// its progress bar: along the row's foot, inside it, from after the cover's 44 to the right pad
		Box rb = rowProgress(rl.row[0]);
		CHECK_EQ(rb.x, rl.row[0].x + 68);
		CHECK_EQ(rb.x + rb.w, rl.row[0].x + rl.row[0].w - 12);
		CHECK(rb.h == ROW_BAR_H && rb.y > rl.row[0].y + rl.row[0].h / 2 + 16 && rb.y + rb.h < rl.row[0].y + rl.row[0].h);
		// a series page: its keys (two fixed, the rest shared) across the inner body, its rows under them
		SeriesPage sp = seriesPage(sh.body, true);
		std::vector<Box> keys = keyRow(sp.keys, {150, 0, 0, 64, 64});
		CHECK_EQ(keys[0].w, 150);
		CHECK_EQ(keys[1].w, keys[2].w);
		CHECK_EQ(keys[4].x + keys[4].w, sp.keys.x + sp.keys.w);
		CHECK_EQ(keys[1].x, keys[0].x + 150 + 8);
		CHECK_EQ(keys[0].h, 56);
		CHECK_EQ(sp.rows.y, sh.body.y + 56 + 8);
		CHECK_EQ(sp.rows.y + sp.rows.h, sh.body.y + sh.body.h);
		CHECK_EQ(seriesPage(sh.body, false).rows.y, sh.body.y);
		CHECK_EQ(rowList(sp.rows, 20, 0).shown, 5);
		Box ck = rowKey(rl.row[0], 120);
		CHECK_EQ(ck.x + ck.w, rl.row[0].x + rl.row[0].w - 8);
		CHECK_EQ(ck.h, 44);
		CHECK_EQ(ck.y, rl.row[0].y + 8);
	}

	// the List sheet: a header, seven rows 46 tall, the rows clear of the hint bar
	ListSheet ls = listSheet(7);
	CHECK_EQ(ls.box.h, 11 + 54 + 7 * 46 + 8 + 30);
	CHECK_EQ(ls.box.y + ls.box.h, 480);
	CHECK_EQ(ls.head.h, 54);
	CHECK_EQ(ls.row(0).y, ls.head.y + 54);
	CHECK_EQ(ls.row(0).h, 46);
	CHECK_EQ(ls.row(6).y + 46 + 8, ls.hints.y);
	CHECK_EQ(ls.row(0).w, 608);
	CHECK_EQ(listSheet(0).box.h, 11 + 54 + 8 + 30);
	CHECK_EQ(listSheet(3, 40).rowsY, listSheet(3, 40).head.y + 40);
	// a body's own height (the Equalizer tab): the most a sheet may be, the rows left unused
	ListSheet eq = listSheetBody(470 - 11 - 54 - 8 - 30);
	CHECK_EQ(eq.box.h, 470);
	CHECK_EQ(eq.rows, 0);
	CHECK_EQ(eq.box.y, 10);
	CHECK_EQ(eq.head.y, 21);
	CHECK_EQ(eq.hints.y - 8 - (eq.head.y + eq.head.h + 4), 363);	// the EQ's body, the bands 311 tall
	CHECK_EQ(listSheetBody(0).box.h, 226);	// never shorter than a sheet may be
	CHECK_EQ(listSheetBody(9999).box.h, 470);
	// the scroll that keeps the cursor shown, kept inside the list
	CHECK_EQ(listScroll(0, 0, 7, 42), 0);
	CHECK_EQ(listScroll(6, 0, 7, 42), 0);
	CHECK_EQ(listScroll(7, 0, 7, 42), 1);
	CHECK_EQ(listScroll(20, 0, 7, 42), 14);
	CHECK_EQ(listScroll(3, 10, 7, 42), 3);
	CHECK_EQ(listScroll(41, 30, 7, 42), 35);
	CHECK_EQ(listScroll(2, 0, 7, 3), 0);
	CHECK_EQ(listScroll(9, 99, 7, 0), 0);
	// a finger's drag: one row per row pitch, rounded, inside the list (the same maths for Files, Playlists and the
	// shell's lists: a drag up scrolls down)
	CHECK_EQ(dragScroll(0, 300, 300, 52, 0, 20, 7), 0);	// no travel
	CHECK_EQ(dragScroll(0, 300, 250, 52, 0, 20, 7), 1);	// 50 up: one row (rounded)
	CHECK_EQ(dragScroll(0, 300, 320, 52, 0, 20, 7), 0);	// 20 down at the top: nothing to go back to
	CHECK_EQ(dragScroll(4, 300, 510, 52, 0, 20, 7), 0);	// 210 down from 4: four rows back, clamped at its start
	CHECK_EQ(dragScroll(2, 300, 60, 52, 0, 20, 7), 7);	// 240 up: five rows on
	CHECK_EQ(dragScroll(0, 300, 3002, 52, 0, 20, 7), 0);
	CHECK_EQ(dragScroll(0, 300, -2100, 52, 0, 20, 7), 13);	// the far end: the last window, never past n - shown
	CHECK_EQ(dragScroll(-1, 300, 300, 46, -1, 20, 7), -1);	// a list with a ".." row keeps its start
	CHECK_EQ(dragScroll(0, 300, 300, 0, 0, 20, 7), 0);	// (no pitch: nothing moves)
	// the row under a finger at a drag's lift: its own y in the scrolled list, not one row per scroll step. At a
	// clamped end (the list can't scroll) the finger still moved over another row; off the rows, the nearest
	CHECK_EQ(rowAt(200, 120, 0, 7, 8), 1);
	CHECK_EQ(rowAt(320, 120, 0, 7, 8), 4);	// dragged down at the top: the list stays, the highlight follows the finger
	CHECK_EQ(rowAt(250, 120, 1, 7, 8), 3);	// scrolled a row: the same row is still under the finger
	CHECK_EQ(rowAt(100, 120, 2, 7, 8), 2);	// above the rows: the first one shown
	CHECK_EQ(rowAt(500, 120, 2, 7, 8), 7);	// below them: the last the list has
	CHECK_EQ(rowAt(400, 120, 0, 7, 3), 2);
	CHECK_EQ(rowAt(400, 120, 9, 7, 8), 7);
	CHECK_EQ(rowAt(400, 120, 0, 7, 0), 0);

	// the More sheet: four tiles over two columns of rows
	SheetSpec spec{4, 4, 2, 0};
	Sheet sh = sheet(spec);
	CHECK_EQ(sh.box.x, 0);
	CHECK_EQ(sh.box.w, 640);
	CHECK_EQ(sh.box.y + sh.box.h, 480);
	CHECK_EQ(sh.box.h, 11 + 54 + 68 + 92 + 8 + 30);
	CHECK_EQ(sh.tile(0).x, 16);
	CHECK_EQ(sh.tile(0).w, 146);
	CHECK_EQ(sh.tile(0).h, 60);
	CHECK_EQ(sh.tile(3).x + sh.tile(3).w, 624);
	CHECK_EQ(sh.row(0).w, 296);
	CHECK_EQ(sh.row(1).x, 16 + 296 + 16);
	CHECK_EQ(sh.row(2).y, sh.row(0).y + 46);
	CHECK_EQ(sh.row(3).y + sh.row(3).h + 8, sh.hints.y);	// the rows end clear of the hint bar
	CHECK_EQ(sh.tile(0).y + 60 + 8, sh.row(0).y);
	CHECK(sh.item(2).x == sh.tile(2).x && sh.item(5).x == sh.row(1).x);
	CHECK_EQ(sheet({0, 1, 1, 0}).box.h, 226);	// never shorter
	CHECK_EQ(sheet({0, 20, 1, 0}).box.h, 470);	// nor taller
	// the cursor: along the tiles, down to the column under them, across the columns, up to the tile over
	CHECK_EQ(sheetMove(spec, 0, Dir::Right), 1);
	CHECK_EQ(sheetMove(spec, 3, Dir::Right), 3);
	CHECK_EQ(sheetMove(spec, 0, Dir::Left), 0);
	CHECK_EQ(sheetMove(spec, 0, Dir::Up), 0);
	CHECK_EQ(sheetMove(spec, 0, Dir::Down), 4);
	CHECK_EQ(sheetMove(spec, 1, Dir::Down), 4);
	CHECK_EQ(sheetMove(spec, 2, Dir::Down), 5);
	CHECK_EQ(sheetMove(spec, 3, Dir::Down), 5);
	CHECK_EQ(sheetMove(spec, 4, Dir::Right), 5);
	CHECK_EQ(sheetMove(spec, 5, Dir::Right), 5);
	CHECK_EQ(sheetMove(spec, 5, Dir::Left), 4);
	CHECK_EQ(sheetMove(spec, 4, Dir::Down), 6);
	CHECK_EQ(sheetMove(spec, 6, Dir::Down), 6);
	CHECK_EQ(sheetMove(spec, 6, Dir::Up), 4);
	CHECK_EQ(sheetMove(spec, 4, Dir::Up), 0);
	CHECK_EQ(sheetMove(spec, 5, Dir::Up), 2);
	// three rows in two columns (no Play on): the odd last row has nothing to its right, nor under the right column
	SheetSpec three{4, 3, 2, 0};
	CHECK_EQ(sheetMove(three, 6, Dir::Right), 6);
	CHECK_EQ(sheetMove(three, 5, Dir::Down), 5);
	CHECK_EQ(sheetMove(three, 4, Dir::Down), 6);
	CHECK_EQ(sheetMove(three, 99, Dir::Left), 6);	// (a cursor past the end: clamped first)
	// one column, no tiles: a plain list
	SheetSpec list{0, 3, 1, 0};
	CHECK_EQ(sheetMove(list, 0, Dir::Down), 1);
	CHECK_EQ(sheetMove(list, 2, Dir::Down), 2);
	CHECK_EQ(sheetMove(list, 0, Dir::Up), 0);
	CHECK_EQ(sheetMove(list, 1, Dir::Right), 1);
	CHECK_EQ(sheetMove({0, 0, 1, 0}, 3, Dir::Down), 0);

	// the player's More: the five chips first (under the cursor on opening), then the tiles and the rows
	SheetSpec player{4, 4, 2, 0, 5};
	Sheet ps = sheet(player);
	CHECK_EQ(ps.box.h, 11 + 54 + 52 + 8 + 60 + 8 + 2 * 46 + 8 + 30);
	CHECK_EQ(ps.chip(0).y, ps.head.y + 54);
	CHECK_EQ(ps.chip(0).h, 52);
	CHECK_EQ(ps.chip(0).x, 16);
	CHECK_EQ(ps.chip(4).x + ps.chip(4).w, 624);	// the last chip ends on the sheet's right edge
	CHECK_EQ(ps.tile(0).y, ps.chip(0).y + 52 + 8);
	CHECK_EQ(ps.row(0).y, ps.tile(0).y + 60 + 8);
	CHECK(ps.item(0).x == ps.chip(0).x && ps.item(5).x == ps.tile(0).x && ps.item(9).x == ps.row(0).x);
	CHECK_EQ(sheetMove(player, 0, Dir::Right), 1);
	CHECK_EQ(sheetMove(player, 4, Dir::Right), 4);
	CHECK_EQ(sheetMove(player, 0, Dir::Up), 0);
	CHECK_EQ(sheetMove(player, 0, Dir::Down), 5);	// the chip's column, in the tiles
	CHECK_EQ(sheetMove(player, 4, Dir::Down), 8);
	CHECK_EQ(sheetMove(player, 5, Dir::Down), 9);	// the tile's column, in the rows
	CHECK_EQ(sheetMove(player, 8, Dir::Down), 10);
	CHECK_EQ(sheetMove(player, 9, Dir::Up), 5);
	CHECK_EQ(sheetMove(player, 10, Dir::Up), 7);
	// a photo's: four chips 147 wide over rows, and no tiles
	SheetSpec photo{0, 3, 1, 0, 4};
	Sheet ph = sheet(photo);
	CHECK_EQ(ph.chip(0).w, 146);
	CHECK_EQ(sheetMove(photo, 3, Dir::Down), 4);
	CHECK_EQ(sheetMove(photo, 0, Dir::Down), 4);
	CHECK_EQ(sheetMove(photo, 4, Dir::Up), 0);
	CHECK_EQ(sheetMove(photo, 2, Dir::Up), 2);	// (the chips are the first row: UP stays)

	// the Settings page: ten tiles, two a row, all inside; a group's seven rows 46 tall, clear of the help and hints
	Box tiles{16, SET_TILE_TOP, 608, 5 * SET_TILE_H + 4 * SET_TILE_GAP};
	// the header's strip is 54 tall and holds the title beside its back key: there is no title row, so the page starts
	// under the strip, and the tiles end above the hint bar's rule
	CHECK(SET_TILE_TOP > 54 && SET_ROW_TOP > 54);
	CHECK(tiles.y + tiles.h < PANEL_H - HINTS_H);
	for (int i = 0; i < 10; i++)
	{
		Box t = settingsTile(tiles, 10, 2, i);
		CHECK(t.x >= tiles.x && t.x + t.w <= tiles.x + tiles.w);
		CHECK(t.y >= tiles.y && t.y + t.h <= tiles.y + tiles.h);
		CHECK_EQ(t.h, SET_TILE_H);
		if (i % 2) CHECK_EQ(t.x, settingsTile(tiles, 10, 2, i - 1).x + settingsTile(tiles, 10, 2, i - 1).w + SET_TILE_GAP);
		if (i >= 2) CHECK_EQ(t.y, settingsTile(tiles, 10, 2, i - 2).y + SET_TILE_H + SET_TILE_GAP);
	}
	CHECK_EQ(settingsTile(tiles, 10, 2, 9).x + settingsTile(tiles, 10, 2, 9).w, 624);
	CHECK_EQ(settingsTile(tiles, 10, 2, 9).y + SET_TILE_H, SET_TILE_TOP + 5 * SET_TILE_H + 4 * SET_TILE_GAP);
	SettingsRows sr = settingsRows();
	CHECK_EQ(sr.row(0).y, SET_ROW_TOP);
	CHECK_EQ(sr.row(0).h, SET_ROW_H - 2);
	for (int i = 1; i < SET_ROWS; i++) CHECK_EQ(sr.row(i).y, sr.row(i - 1).y + SET_ROW_H);
	CHECK_EQ(sr.row(SET_ROWS - 1).y + sr.row(SET_ROWS - 1).h, SET_ROW_TOP + SET_ROWS * SET_ROW_H - 2);
	CHECK(sr.row(SET_ROWS - 1).y + sr.row(SET_ROWS - 1).h < sr.help.y);	// the help's line starts under the rows
	CHECK_EQ(sr.help.y + sr.help.h, 444);	// two lines, clear of the hint bar's rule at 450
	CHECK_EQ(sr.row(0).x, MARGIN);
	CHECK_EQ(sr.row(0).w, PANEL_W - 2 * MARGIN);

	// About's support QR, large on the top panel: a square quiet zone centred across it, the code inside with a pad
	// all round, the address's line under it, all inside the panel and as large as the height allows
	{
		QrPanel q = qrPanel(640, 480);
		CHECK_EQ(q.quiet.w, q.quiet.h);
		CHECK_EQ(q.quiet.x, (640 - q.quiet.w) / 2);
		CHECK(q.quiet.y >= 8 && q.quiet.y + q.quiet.h < q.line.y);
		CHECK(q.line.y + q.line.h <= 480 - 8);
		CHECK_EQ(q.code.w, q.code.h);
		CHECK(q.code.x > q.quiet.x && q.code.x + q.code.w < q.quiet.x + q.quiet.w);
		CHECK(q.code.y > q.quiet.y && q.code.y + q.code.h < q.quiet.y + q.quiet.h);
		// (the code is the larger part of the white box and most of the panel's height)
		CHECK(q.code.w > q.quiet.w * 3 / 4);
		CHECK(q.code.h > 480 * 3 / 5);
		// a second size (a HiDPI panel): the same layout, twice as many pixels, nothing off its edge
		QrPanel b = qrPanel(1280, 960);
		CHECK(b.quiet.y >= 16 && b.line.y + b.line.h <= 960 - 16);
		CHECK_EQ(b.quiet.w, b.quiet.h);
		CHECK(b.code.h > 960 * 3 / 5);
	}

	// the Visualizer tab's style grid: the styles, five a row, inside its area, in rows that meet its edges
	Box grid{16, 300, 608, 3 * 46 + 2 * 6};
	auto cells = gridCells(grid, VIS_SHOWN_COUNT, 5, 6);
	CHECK_EQ((int)cells.size(), VIS_SHOWN_COUNT);
	CHECK_EQ(cells[0].x, 16);
	CHECK_EQ(cells[4].x + cells[4].w, 624);
	CHECK_EQ(cells[0].h, 46);
	CHECK_EQ(cells[5].y, cells[0].y + cells[0].h + 6);
	CHECK_EQ(cells[VIS_SHOWN_COUNT - 1].y + cells[VIS_SHOWN_COUNT - 1].h, grid.y + grid.h);
	for (int i = 0; i < (int)cells.size(); i++)
	{
		CHECK(cells[i].x >= grid.x && cells[i].x + cells[i].w <= grid.x + grid.w);
		CHECK(cells[i].y >= grid.y && cells[i].y + cells[i].h <= grid.y + grid.h);
		for (int j = i + 1; j < (int)cells.size(); j++)
			CHECK(cells[i].x + cells[i].w <= cells[j].x || cells[j].x + cells[j].w <= cells[i].x ||
				cells[i].y + cells[i].h <= cells[j].y || cells[j].y + cells[j].h <= cells[i].y);
	}
	CHECK(gridCells(grid, 0, 5).empty());

	// the player screen: everything inside the panel, nothing over anything else, every key a finger's size
	for (int chips : {4, 5})
	{
		PlayerLayout l = playerLayout(chips);
		std::vector<Box> all{l.back, l.more, l.title, l.line, l.bar, l.times, l.next, l.hints};
		for (auto& b : l.transport) all.push_back(b);
		for (auto& b : l.keys) all.push_back(b);
		for (int i = 0; i < l.chips; i++) all.push_back(l.chip[i]);
		CHECK_EQ(l.chips, chips);
		for (size_t i = 0; i < all.size(); i++)
		{
			CHECK(all[i].x >= 0 && all[i].y >= 0 && all[i].x + all[i].w <= PANEL_W && all[i].y + all[i].h <= PANEL_H);
			for (size_t j = i + 1; j < all.size(); j++)
			{
				bool apart = all[i].x + all[i].w <= all[j].x || all[j].x + all[j].w <= all[i].x || all[i].y + all[i].h <= all[j].y ||
					all[j].y + all[j].h <= all[i].y;
				if (!apart) fprintf(stderr, "player layout: %zu over %zu (%d chips)\n", i, j, chips);
				CHECK(apart);
			}
		}
		for (auto& b : l.transport) CHECK(b.h >= 56 && b.w >= 56);
		for (auto& b : l.keys) CHECK(b.h >= 56);
		CHECK_EQ(l.transport[2].w, 176);
		CHECK_EQ(l.transport[0].h, 76);
		// the rows 8 apart, the Next line 4 over the hint bar
		CHECK_EQ(l.keys[0].y - (l.transport[2].y + l.transport[2].h), 8);
		CHECK_EQ(l.chip[0].y - (l.keys[0].y + l.keys[0].h), 8);
		CHECK_EQ(l.next.y - (l.chip[0].y + l.chip[0].h), 8);
		CHECK_EQ(l.next.y + l.next.h, l.hints.y - 4);
		CHECK_EQ(l.chip[chips - 1].x + l.chip[chips - 1].w, 624);
		// the touch areas: the header's keys to the panel's edges; the bar's row and the chapter line's don't meet
		CHECK(l.backHit.hit(0, 0) && l.moreHit.hit(639, 0) && !l.backHit.hit(l.moreHit.x, 10));
		CHECK(l.lineHit.y + l.lineHit.h <= l.barHit.y);
		CHECK(l.barHit.y + l.barHit.h <= l.transport[0].y);
		CHECK(l.barHit.hit(l.bar.x, l.bar.y) && l.barHit.hit(l.times.x + 4, l.times.y + 4));
	}
	CHECK_EQ(playerLayout(9).chips, PLAYER_CHIPS_MAX);
	// a song's Repeat mark: the Next row's right end, a finger's size, the line a gap short of it; none on a video
	{
		PlayerLayout v = playerLayout(5), s = playerLayout(5, true);
		CHECK_EQ(v.repeat.w, 0);
		CHECK_EQ(v.next.x + v.next.w, 624);
		CHECK_EQ(s.repeat.x + s.repeat.w, 624);
		CHECK(s.repeat.w >= 44 && s.repeat.h >= 44);
		CHECK_EQ(s.repeat.y, s.next.y);
		CHECK_EQ(s.repeat.h, s.next.h);
		CHECK_EQ(s.repeat.x - (s.next.x + s.next.w), 8);
		CHECK_EQ(s.next.x, v.next.x);
	}

	// the D-pad's UP / DOWN are the volume on the player (a key, not a layout): LEFT / RIGHT are the seek's

	// a chip's value for a track: the language; two in one language: what tells them apart; none: its number
	Track en;
	en.type = TrackType::Audio;
	en.lang = "eng";
	en.codec = "ac3";
	Track commentary = en;
	commentary.title = "Commentary";
	Track fr = en;
	fr.lang = "fre";
	Track none;
	none.type = TrackType::Audio;
	CHECK_EQ(chipTrack(en, 1, {en, fr}), std::string("English"));
	CHECK_EQ(chipTrack(commentary, 2, {en, commentary, fr}), std::string("English \xC2\xB7 Commentary"));
	CHECK_EQ(chipTrack(en, 1, {en, commentary}), std::string("English \xC2\xB7 ") + codecName("ac3"));
	CHECK_EQ(chipTrack(none, 3, {en, none}), std::string("Track 3"));
	Track sub = en;
	sub.type = TrackType::Sub;	// (the same language in another kind of track doesn't count)
	CHECK_EQ(chipTrack(en, 1, {en, sub}), std::string("English"));
	CHECK_EQ(caps("Top screen 2"), std::string("TOP SCREEN 2"));

	{	// the mini bar's measures, kept as Quick settings' Now playing block data: its mark and progress line stay in
		// the box it is given
		Box box = {24, 100, 560, 64};
		MiniBar m = miniBar(box);
		CHECK_EQ(m.box.x, box.x);
		CHECK_EQ(m.box.y, box.y);
		CHECK_EQ(m.box.w, box.w);
		CHECK_EQ(m.box.h, box.h);
		CHECK(m.mark.x >= m.box.x && m.mark.y >= m.box.y && m.mark.x + m.mark.w <= m.box.x + m.box.w);
		CHECK(m.mark.y + m.mark.h <= m.box.y + m.box.h);
		CHECK(m.line.x >= m.box.x && m.line.x + m.line.w <= m.box.x + m.box.w);
		CHECK(m.line.y + m.line.h <= m.box.y + m.box.h);
		CHECK(m.textX > m.mark.x + m.mark.w && m.textX < m.rightX);
	}
	{
		// Home inside the shell's body: the content column, Continue, the filter strip, four cards and the chevron,
		// the three shortcuts; nothing over another, the row ending on the column's right edge
		Box body{78, 60, 562, 390};
		std::vector<int> widths{60, 80, 80, 80};
		HomePage h = homePage(body, true, true, 4, true, widths);
		CHECK_EQ(h.inner.x, 90);
		CHECK_EQ(h.inner.w, 538);
		CHECK_EQ(h.inner.y, body.y);
		CHECK(h.cont.h == HOME_CONTINUE_H);
		CHECK_EQ((int)h.chips.chip.size(), 4);
		CHECK_EQ(h.chipStrip.h, CHIP_STRIP);
		CHECK_EQ(h.chipStrip.y - (h.cont.y + h.cont.h), 12);
		CHECK_EQ(h.card[0].y - (h.chipStrip.y + h.chipStrip.h), 8);
		CHECK(h.cont.y + h.cont.h <= h.chipStrip.y);
		CHECK(h.chipStrip.y + h.chipStrip.h <= h.card[0].y);
		CHECK_EQ(h.cards, 4);
		CHECK(!overlaps(h.card[0], h.card[1]));
		CHECK(h.more.x >= h.card[3].x + RECENT_W + GAP);
		CHECK_EQ(h.card[1].x - h.card[0].x, ALBUM_ART + ALBUM_COL_GAP);	// the albums grid's pitch
		CHECK_EQ(h.card[0].h, ALBUM_CELL_H);
		CHECK_EQ(h.more.x + h.more.w, h.inner.x + h.inner.w);
		CHECK_EQ(h.shortcuts, 3);
		CHECK_EQ(h.shortcut[2].x + h.shortcut[2].w, h.inner.x + h.inner.w);
		CHECK_EQ(h.shortcut[0].y - (h.card[0].y + h.card[0].h), 8);
		CHECK(h.card[0].y + h.card[0].h <= h.shortcut[0].y);
		CHECK(h.shortcut[0].y + h.shortcut[0].h <= h.inner.y + h.inner.h);
		// with the mini bar over the foot the shortcut row no longer fits: Continue + Recent only
		HomePage m = homePage({78, 60, 562, 322}, true, true, 4, true, widths);
		CHECK_EQ(m.shortcuts, 0);
		CHECK(m.card[0].y + m.card[0].h <= m.inner.y + m.inner.h);
		// no Continue: the filter strip takes the top; two cards and no chevron
		HomePage n = homePage(body, false, true, 2, false, widths);
		CHECK_EQ(n.cont.w, 0);
		CHECK_EQ(n.chipStrip.y, n.inner.y);
		CHECK_EQ(n.cards, 2);
		CHECK_EQ(n.more.w, 0);
		CHECK(n.chipStrip.y + n.chipStrip.h <= n.card[0].y);
		// a kind chosen that leaves no card: the chips and the shortcuts stay (that is how it is changed back)
		HomePage f = homePage(body, false, true, 0, false, widths);
		CHECK_EQ(f.cards, 0);
		CHECK_EQ(f.shortcuts, 3);
		CHECK(f.chipStrip.y + f.chipStrip.h <= f.shortcut[0].y);
		// nothing played: no strip, cards or shortcuts (the empty state's page)
		HomePage e = homePage(body, false, false, 0, false, widths);
		CHECK_EQ(e.chipStrip.h, 0);
		CHECK_EQ(e.cards, 0);
		CHECK_EQ(e.more.w, 0);
		CHECK_EQ(e.shortcuts, 0);
	}
	{
		// All recent: the kind chips under the header, then the list's rows at the browser's own first row (84),
		// seven of them above the hint bar, six with the mini bar over the foot
		Box body{78, 60, 562, 390};
		AllRecentPage a = allRecentPage(body);
		CHECK_EQ(a.chipStrip.y, body.y - 4);
		CHECK_EQ(a.chipStrip.y + a.chipStrip.h, 84);
		CHECK_EQ(a.rowY, 84);
		CHECK_EQ(a.shown, 7);
		CHECK(!overlaps(a.chipStrip, a.row(0)));
		for (int i = 0; i < a.shown; i++)
		{
			CHECK(a.row(i).x == a.inner.x && a.row(i).w == a.inner.w);
			CHECK(a.row(i).y + a.row(i).h <= body.y + body.h);
			if (i) CHECK(a.row(i).y == a.row(i - 1).y + a.row(i - 1).h);
		}
		AllRecentPage m = allRecentPage({78, 60, 562, 322});
		CHECK_EQ(m.shown, 6);
	}
	{	// Files: the rows, the footer and the select bar inside the shell's body
		lay::Shell s = lay::shell();
		lay::FilesPage f = lay::filesPage(s.body, 40, false, true);
		CHECK_EQ(f.rows.x, s.body.x + lay::MARGIN);
		CHECK_EQ(f.rows.w, s.body.w - 2 * lay::MARGIN);
		CHECK_EQ(f.shown, 7);	// (396 - 24) / 52
		for (int i = 0; i < f.shown; i++)
		{
			CHECK_EQ(f.row(i).h, lay::FILE_ROW_H);
			CHECK_EQ(f.row(i).y, s.body.y + i * lay::FILE_ROW_H);
			CHECK(f.row(i).x >= 0 && f.row(i).x + f.row(i).w <= lay::PANEL_W && f.row(i).y + f.row(i).h <= lay::PANEL_H);
			if (i) CHECK_EQ(f.row(i).y, f.row(i - 1).y + f.row(i - 1).h);
		}
		CHECK_EQ(f.footer.y + f.footer.h, s.body.y + s.body.h);
		CHECK_EQ(f.footer.x + f.footer.w, f.rows.x + f.rows.w);
		CHECK(f.row(f.shown - 1).y + f.row(f.shown - 1).h <= f.footer.y);
		// selecting: six rows above a 56-tall bar of four keys at the body's foot
		lay::FilesPage sel = lay::filesPage(s.body, 40, true, true);
		CHECK_EQ(sel.shown, 6);
		CHECK_EQ(sel.footer.w, 0);
		CHECK_EQ(sel.bar[0].x, sel.rows.x);
		CHECK_EQ(sel.bar[3].x + sel.bar[3].w, sel.rows.x + sel.rows.w);
		CHECK_EQ(sel.bar[0].y, s.body.y + s.body.h - lay::FILE_SELBAR_H);
		CHECK(sel.row(sel.shown - 1).y + sel.row(sel.shown - 1).h <= sel.bar[0].y);
		for (int i = 1; i < 4; i++)
			CHECK(sel.bar[i - 1].x + sel.bar[i - 1].w <= sel.bar[i].x || sel.bar[i].x + sel.bar[i].w <= sel.bar[i - 1].x);
		// adding to a playlist: three keys, picking a folder: two, each across the same bar
		for (int keys = 2; keys <= 3; keys++)
		{
			lay::FilesPage add = lay::filesPage(s.body, 40, true, true, keys);
			CHECK_EQ(add.shown, sel.shown);
			CHECK_EQ(add.bar[0].x, add.rows.x);
			CHECK_EQ(add.bar[keys - 1].x + add.bar[keys - 1].w, add.rows.x + add.rows.w);
			CHECK_EQ(add.bar[keys].w, 0);
		}
		// the places (Files' first page): 84-pitch rows, each a 76-tall card; a storage's name, free room, bar and
		// "used of total" inside it without touching; a folder's two lines
		lay::FilesPage pl = lay::filesPage(s.body, 3, false, true, 4, lay::PLACE_ROW_H);
		CHECK_EQ(pl.shown, 3);
		CHECK_EQ(lay::filesPage(s.body, 40, false, true, 4, lay::PLACE_ROW_H).shown, 4);	// (396 - 24) / 84
		for (int i = 0; i < pl.shown; i++)
		{
			CHECK_EQ(pl.row(i).h, lay::PLACE_ROW_H);
			if (i) CHECK_EQ(pl.row(i).y, pl.row(i - 1).y + lay::PLACE_ROW_H);
			CHECK(pl.row(i).y + pl.row(i).h <= pl.footer.y);
			for (int cap = 0; cap < 2; cap++)
			{
				lay::PlaceRow r = lay::placeRow(pl.row(i), cap == 1);
				auto inside = [&](lay::Box b) {
					return b.x >= r.card.x && b.x + b.w <= r.card.x + r.card.w && b.y >= r.card.y && b.y + b.h <= r.card.y + r.card.h;
				};
				CHECK_EQ(r.card.h, lay::PLACE_CARD_H);
				CHECK(r.card.y >= pl.row(i).y && r.card.y + r.card.h <= pl.row(i).y + pl.row(i).h);
				CHECK(r.card.h >= 44);	// a touch target
				CHECK(inside(r.icon) && inside(r.name) && inside(r.detail));
				CHECK(r.name.x >= r.icon.x + r.icon.w + lay::SP8);
				CHECK(r.name.y + r.name.h <= r.detail.y);
				if (cap)
				{
					CHECK(inside(r.free) && inside(r.bar));
					CHECK(r.name.x + r.name.w <= r.free.x);
					CHECK_EQ(r.bar.h, lay::PLACE_BAR_H);
					CHECK(r.name.y + r.name.h <= r.bar.y && r.bar.y + r.bar.h <= r.detail.y);
					CHECK_EQ(r.bar.x, r.name.x);
					CHECK_EQ(r.bar.x + r.bar.w, r.free.x + r.free.w);
				}
				else CHECK(r.free.w == 0 && r.bar.w == 0);
			}
		}
		// no rows, no negative boxes
		lay::FilesPage none = lay::filesPage(s.body, 0, false, false);
		CHECK_EQ(none.shown, 0);
		// the header: back at the left of the main, More at its right, title and crumb between
		lay::FilesHeader h = lay::filesHeader(s.header);
		CHECK_EQ(h.back.x, s.header.x + 10);
		CHECK_EQ(h.more.x + h.more.w, s.header.x + s.header.w - 10);
		CHECK(h.backHit.hit(s.header.x, 0) && h.moreHit.hit(lay::PANEL_W - 1, 0));
		CHECK(h.title.x > h.back.x + h.back.w && h.title.x + h.title.w < h.more.x);
		CHECK_EQ(h.crumb.x, h.title.x);
		// the clip bar: inside the body's width, its keys at the right
		lay::FilesClip c = lay::filesClipBar(s.body);
		CHECK_EQ(c.box.x, s.body.x + lay::MARGIN);
		CHECK_EQ(c.box.x + c.box.w, s.body.x + s.body.w - lay::MARGIN);
		CHECK_EQ(c.box.y + c.box.h, s.body.y + s.body.h);
		CHECK_EQ(c.key[1].x + c.key[1].w, c.box.x + c.box.w - 8);
		CHECK(c.key[0].x > c.box.x && c.text.x + c.text.w < c.key[0].x);
		for (auto& k : c.key) CHECK(k.x >= 0 && k.x + k.w <= lay::PANEL_W && k.y >= 0 && k.y + k.h <= lay::PANEL_H);
		// Info: 26-tall rows down the body, scrolled
		CHECK_EQ(lay::fileInfoShown(s.body), (s.body.h - 16) / lay::FILE_INFO_ROW);
		CHECK_EQ(lay::fileInfoRow(s.body, 0).y, s.body.y + 8);
		CHECK_EQ(lay::fileInfoRow(s.body, 1).y, s.body.y + 8 + lay::FILE_INFO_ROW);
		{
			lay::Box b = lay::fileInfoRow(s.body, lay::fileInfoShown(s.body) - 1);
			CHECK(b.x >= 0 && b.x + b.w <= lay::PANEL_W && b.y >= 0 && b.y + b.h <= lay::PANEL_H);
		}
	}
	// a playlist's page: the keys, the rows, the select / move bar, inside the shell's body
	{
		auto apart = [](Box a, Box b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; };
		Box body = lay::shell().body;
		PlaylistPage p = playlistPage(body, 3, 0);
		CHECK_EQ(p.rows, 5);
		CHECK_EQ(p.key[0].x, p.list.x);
		CHECK_EQ(p.key[2].x + p.key[2].w, p.list.x + p.list.w);
		CHECK_EQ(p.key[2].w, PL_ADD_W);
		CHECK_EQ(p.key[0].y, body.y + PL_PAD);
		CHECK_EQ(p.list.y, p.key[0].y + PL_KEYS_H + GAP);
		Box pieces[] = {p.key[0], p.key[1], p.key[2]};
		for (Box b : pieces)
		{
			CHECK_EQ(b.x >= body.x && b.x + b.w <= body.x + body.w, true);
			CHECK_EQ(b.y >= body.y && b.y + b.h <= body.y + body.h, true);
		}
		CHECK_EQ(apart(p.key[0], p.key[1]) && apart(p.key[1], p.key[2]), true);
		for (int i = 0; i < p.rows; i++)
		{
			Box r = p.row(i);
			CHECK_EQ(r.x >= body.x && r.x + r.w <= body.x + body.w, true);
			CHECK_EQ(r.y >= p.list.y && r.y + r.h <= body.y + body.h, true);
			CHECK_EQ(r.h, PL_ROW_H);
			if (i) CHECK_EQ(apart(r, p.row(i - 1)), true);
		}
		// the select bar: three keys at the body's foot, the rows ending 6 above them
		PlaylistPage s = playlistPage(body, 3, 3);
		CHECK_EQ(s.rows, 4);
		CHECK_EQ(s.bar.y + s.bar.h, body.y + body.h);
		CHECK_EQ(s.barKey[0].x, s.list.x);
		CHECK_EQ(s.barKey[2].x + s.barKey[2].w, s.list.x + s.list.w);
		CHECK_EQ(s.list.y + s.list.h <= s.bar.y - PL_FOOT_GAP, true);
		for (int i = 0; i < 3; i++)
		{
			CHECK_EQ(s.barKey[i].h, PL_BAR_H);
			CHECK_EQ(s.barKey[i].y, s.bar.y);
			if (i) CHECK_EQ(apart(s.barKey[i], s.barKey[i - 1]), true);
		}
		// the move bar: two keys; and Liked's page without Add
		PlaylistPage m = playlistPage(body, 2, 2);
		CHECK_EQ(m.rows, 4);
		CHECK_EQ(m.barKey[1].x + m.barKey[1].w, m.list.x + m.list.w);
		CHECK_EQ(apart(m.barKey[0], m.barKey[1]), true);
		CHECK_EQ(m.key[1].x + m.key[1].w, m.list.x + m.list.w);
		// the list of playlists: no keys and no bar: seven rows
		CHECK_EQ(playlistPage(body, 0, 0).rows, 7);
	}
	// the list of playlists: Music's chips, then 46-tall rows to the hint bar; every row inside the body, none over
	// another, the chips over the first row
	{
		Box body = lay::shell().body;
		PlaylistsRoot r = playlistsRoot(body, {90, 90, 110});
		CHECK_EQ((int)r.head.chips.chip.size(), 3);
		CHECK_EQ(r.head.strip.x, body.x + SP12);
		CHECK_EQ(r.rowsY, r.head.strip.y + CHIP_STRIP + SP6);
		CHECK(r.rows >= 6);
		for (int i = 0; i < r.rows; i++)
		{
			Box b = r.row(i);
			CHECK_EQ(b.h, PLAYLIST_ROW_H);
			CHECK(b.x >= body.x && b.x + b.w <= body.x + body.w);
			CHECK(b.y >= r.head.strip.y + CHIP_STRIP && b.y + b.h <= body.y + body.h);
			if (i) CHECK_EQ(b.y, r.row(i - 1).y + PLAYLIST_ROW_H);
		}
		CHECK(r.below.y + r.below.h <= body.y + body.h);
		CHECK_EQ(r.below.y, r.rowsY);
	}
	// Settings inside the shared shell: the header strip's boxes stay in the main strip, and the page's tiles and
	// rows stay in the body, with the help under the seventh row
	{
		Shell sh = shell();
		PlayerLayout h = shellHeader(sh.main);
		CHECK(h.back.x >= sh.main.x && h.back.x + h.back.w <= sh.main.x + sh.main.w);
		CHECK(h.more.x >= sh.main.x && h.more.x + h.more.w <= sh.main.x + sh.main.w);
		CHECK(h.back.x + h.back.w < h.more.x);
		CHECK_EQ(h.title.x, sh.main.x + MARGIN);
		CHECK_EQ(h.title.x + h.title.w, sh.main.x + sh.main.w - MARGIN);
		CHECK(h.hints.x == sh.main.x && h.hints.w == sh.main.w && h.hints.y == 480 - HINTS_H);
		Box body = settingsBody(sh.body);
		CHECK_EQ(body.x, sh.body.x + MARGIN);
		CHECK_EQ(body.y, sh.body.y + 4);
		CHECK_EQ(body.w, sh.body.w - 2 * MARGIN);
		CHECK(body.x >= sh.main.x && body.x + body.w <= sh.main.x + sh.main.w);
		Box tiles = settingsTiles(sh.body, 5);
		int bottom = sh.body.y + sh.body.h;
		CHECK(tiles.y + tiles.h <= bottom);
		for (int i = 0; i < 10; i++)
		{
			Box t = settingsTile(tiles, 10, 2, i);
			CHECK(t.x >= body.x && t.x + t.w <= body.x + body.w);
			CHECK(t.y >= body.y && t.y + t.h <= bottom);
			CHECK_EQ(t.h, SET_TILE_H);
			for (int j = i + 1; j < 10; j++)
			{
				Box o = settingsTile(tiles, 10, 2, j);
				CHECK(t.x + t.w <= o.x || o.x + o.w <= t.x || t.y + t.h <= o.y || o.y + o.h <= t.y);
			}
		}
		SettingsRows r = settingsRowsIn(sh.body);
		CHECK_EQ(r.row(0).y, sh.body.y + 4);
		CHECK_EQ(r.row(0).x, body.x);
		CHECK_EQ(r.row(0).w, body.w);
		CHECK_EQ(r.row(SET_ROWS - 1).y + r.row(SET_ROWS - 1).h, sh.body.y + 4 + SET_ROWS * SET_ROW_H - 2);
		CHECK(r.row(SET_ROWS - 1).y + r.row(SET_ROWS - 1).h <= sh.body.y + sh.body.h);
		CHECK(r.help.w > 0);
		CHECK(r.help.y > r.row(SET_ROWS - 1).y + r.row(SET_ROWS - 1).h);
		CHECK(r.help.y + r.help.h <= sh.body.y + sh.body.h);
		CHECK_EQ(r.help.h, 2 * 22);
	}
	{	// a row's stepper: the value centred between its arrows wherever the row starts (the shell's inset body)
		Box row = settingsRowsIn(shell().body).row(0);
		SettingStepper st = settingStepper(row);
		CHECK_EQ(st.nextX, row.x + row.w - 14);
		CHECK_EQ(st.prevX, st.nextX - STEP_VALUE_W);
		CHECK_EQ(st.value.x + st.value.w / 2, (st.prevX + st.nextX) / 2);
		CHECK_EQ(st.value.w, STEP_VALUE_TEXT);
		CHECK_EQ(st.value.y, row.y);
		CHECK_EQ(st.value.h, row.h);
		CHECK(st.value.x > st.prevX && st.value.x + st.value.w < st.nextX);
		CHECK(st.label.x + st.label.w < st.prevX);
		CHECK(stepperBack(st, st.prevX + 1));
		CHECK(!stepperBack(st, st.value.x + st.value.w / 2 + 1));
	}
	{	// Extensions, the rail's section: a row per extension (64), a rule, then Manage extensions (52), all inside
		// the body; with none on the page is the empty state and its one key
		{
			Box body = shell().body;
			ExtPage e = extPage(body, 1);
			CHECK_EQ((int)e.row.size(), 1);
			CHECK_EQ(e.row[0].h, EXT_ROW_H);
			CHECK_EQ(e.row[0].w, body.w - 2 * EXT_PAGE_PAD);
			CHECK_EQ(e.row[0].x, body.x + EXT_PAGE_PAD);
			CHECK_EQ(e.row[0].y, body.y);
			CHECK(kitInside(e.row[0], PANEL_W, PANEL_H));
			CHECK(e.rule.y >= e.row[0].y + e.row[0].h);
			CHECK_EQ(e.rule.h, 1);
			CHECK(e.manage.y > e.rule.y + e.rule.h);
			CHECK_EQ(e.manage.h, EXT_MANAGE_H);
			CHECK_EQ(e.manage.w, e.row[0].w);
			CHECK(e.manage.y + e.manage.h <= body.y + body.h);
			CHECK_EQ(kitApart(e.row[0], e.manage), true);
			// two rows: 8 apart, the rule and Manage still in the body
			ExtPage two = extPage(body, 2);
			CHECK_EQ((int)two.row.size(), 2);
			CHECK_EQ(two.row[1].y, two.row[0].y + EXT_ROW_H + EXT_ROW_GAP);
			CHECK_EQ(kitApart(two.row[0], two.row[1]), true);
			CHECK(two.manage.y + two.manage.h <= body.y + body.h);
			// none on: "No extensions are on" and its one 240-wide key, centred in the body
			ExtEmpty z = extEmpty(body);
			CHECK_EQ(z.key.w, EXT_EMPTY_KEY_W);
			CHECK_EQ(z.key.h, FORM_KEY_H);
			CHECK(kitInside(z.key, PANEL_W, PANEL_H));
			CHECK_EQ(z.key.x + z.key.w / 2, body.x + body.w / 2);
			CHECK(z.key.y > z.lines.y);
			CHECK(z.lines.y > z.title.y);
			CHECK_EQ(z.title.x + z.title.w / 2, body.x + body.w / 2);
			CHECK(z.key.y + z.key.h <= body.y + body.h);
		}
	}
}

// Session: nextPlace, what the player's "Next" line names (Step's own choice, read without stepping)
// ---- kit-new's layouts (kitlayout.h's kit-new block): one named test each ----
static void testKitNewSectionRail()
{
	using namespace lay;
	// Search pinned at the top, Settings at the foot (68 x 50), the Now playing key above it (68 x 44); six sections
	// at 52, none over another
	Rail r = rail(6);
	CHECK_EQ((int)r.cell.size(), 6);
	CHECK_EQ(r.area.w, 78);
	CHECK_EQ(r.search.w, 68);
	CHECK_EQ(r.search.h, RAIL_SEARCH_H);
	CHECK_EQ(r.search.y, RAIL_PAD);
	CHECK_EQ(r.settings.h, RAIL_SETTINGS_H);
	CHECK_EQ(r.settings.h, 50);
	CHECK_EQ(r.settings.y + r.settings.h, PANEL_H - RAIL_PAD);
	// the Now playing key is pinned just above Settings, and its slot is kept while nothing plays
	CHECK_EQ(r.np.w, 68);
	CHECK_EQ(r.np.h, RAIL_NP_H);
	CHECK_EQ(r.np.h, 44);
	CHECK_EQ(r.np.y + r.np.h + RAIL_GAP, r.settings.y);
	CHECK_EQ(r.view.y, r.search.y + r.search.h + RAIL_GAP);
	CHECK_EQ(r.view.y + r.view.h, r.np.y - RAIL_GAP);
	CHECK_EQ(r.cellH, 52);
	CHECK_EQ(r.cellH, RAIL_CELL_H);
	CHECK_EQ(r.maxScroll, 0);
	for (size_t i = 0; i < r.cell.size(); i++)
	{
		CHECK_EQ(r.cell[i].w, 68);
		CHECK_EQ(r.cell[i].h, 52);
		CHECK_EQ(r.cell[i].y, r.view.y + (int)i * (52 + RAIL_GAP));
		CHECK_EQ(kitInside(r.cell[i], RAIL_W - 1, PANEL_H), true);	// left of the rule
		CHECK_EQ(kitApart(r.cell[i], r.settings), true);
		CHECK_EQ(kitApart(r.cell[i], r.np), true);
		CHECK_EQ(kitApart(r.cell[i], r.search), true);	// Search is above the sections' view
		if (i) CHECK_EQ(kitApart(r.cell[i], r.cell[i - 1]), true);
		// a tap on the cell (or beside it, still on the rail) is that section
		CHECK_EQ(railAt(r, r.cell[i].x + 30, r.cell[i].y + 20), (int)i);
		CHECK_EQ(railAt(r, 1, r.cell[i].y + 1), (int)i);
	}
	CHECK_EQ(railAt(r, 40, r.settings.y + 10), 6);
	CHECK_EQ(railAt(r, 40, r.search.y + 10), -1);	// (Search is the shell's own key)
	CHECK_EQ(railAt(r, 40, r.np.y + 10), -1);	// (Now playing too)
	CHECK_EQ(railAt(r, 100, r.cell[0].y + 10), -1);	// off the rail
	// seven: 45-tall cells, all seven in sight, still no scrolling
	Rail seven = rail(7);
	CHECK_EQ((int)seven.cell.size(), 7);
	CHECK_EQ(seven.cellH, 45);
	CHECK_EQ(seven.cellH, RAIL_CELL_H7);
	CHECK_EQ(seven.maxScroll, 0);
	CHECK_EQ(seven.cell[6].y + seven.cell[6].h <= seven.view.y + seven.view.h, true);
	CHECK_EQ(railAt(seven, 40, seven.cell[6].y + 10), 6);
	// the cells' height is the section count's, never playback's: the slot is reserved at every count
	CHECK_EQ(seven.np.y, r.np.y);
	CHECK_EQ(seven.settings.y, r.settings.y);
	// more than fit: a drag scrolls the sections; Settings and the Now playing key stay at the foot, Search on top
	Rail many = rail(9);
	CHECK_EQ((int)many.cell.size(), 9);
	CHECK_EQ(many.cellH, 45);
	CHECK(many.maxScroll > 0);
	CHECK(many.cell[8].y >= many.view.y + many.view.h);	// out of the view: not yet shown
	CHECK_EQ(many.settings.y, seven.settings.y);
	CHECK_EQ(many.np.y, seven.np.y);
	CHECK_EQ(many.search.y, seven.search.y);
	Rail end = rail(9, PANEL_H, many.maxScroll);
	CHECK_EQ(end.scroll, many.maxScroll);
	CHECK_EQ(railAt(end, 40, end.cell[8].y + 10), 8);
	CHECK_EQ(railAt(end, 40, end.cell[2].y + 10), 2);	// (scrolled up, still in the view)
	CHECK_EQ(railAt(end, 40, end.settings.y + 10), 9);
	CHECK_EQ(end.search.y, many.search.y);
	CHECK_EQ(rail(9, PANEL_H, 99999).scroll, many.maxScroll);	// never past its end
	// L / R wrap and pass Search by
	CHECK_EQ(railStep(0, -1, 7), 6);
	CHECK_EQ(railStep(6, 1, 7), 0);
	CHECK_EQ(railStep(2, 1, 7), 3);
	CHECK_EQ(railStep(0, 1, 0), 0);
}

// Console UI (docs/redesign/console-ui): the page rect without the rail, the main menu's boxes and its D-pad
static void testConsoleLayout()
{
	using namespace lay;
	setConsoleLayout(true);
	CHECK_EQ(shell().main.x, 0);
	CHECK_EQ(shell().body.w, PANEL_W);
	setConsoleLayout(false);
	CHECK_EQ(shell().main.x, RAIL_W);
	MainMenu m = mainMenu();
	// eight tiles, inside the panel, under the top row and over the hints, none overlapping
	for (int i = 0; i < MENU_TILES; i++)
	{
		CHECK_EQ(m.tile[i].y >= m.top.y + m.top.h, true);
		CHECK_EQ(m.tile[i].y + m.tile[i].h <= m.hints.y, true);
		CHECK_EQ(m.tile[i].x + m.tile[i].w <= PANEL_W - MENU_PAD, true);
		CHECK_EQ(mainMenuAt(m, m.tile[i].x + 5, m.tile[i].y + 5), i);
		if (i % MENU_COLS) CHECK_EQ(m.tile[i].x >= m.tile[i - 1].x + m.tile[i - 1].w + MENU_GAP, true);
	}
	CHECK_EQ(mainMenuAt(m, m.top.x + 5, m.top.y + 5), MENU_AT_TOP);
	// the D-pad: Down from the top row to the column it left, Up from the first row to the top row, no wrap
	int col = 0;
	CHECK_EQ(mainMenuStep(MENU_AT_TOP, 0, 1, col), 0);
	CHECK_EQ(mainMenuStep(2, 0, -1, col), MENU_AT_TOP);
	CHECK_EQ(mainMenuStep(MENU_AT_TOP, 0, 1, col), 2);
	CHECK_EQ(mainMenuStep(3, 1, 0, col), 3);
	CHECK_EQ(mainMenuStep(4, -1, 0, col), 4);
	CHECK_EQ(mainMenuStep(1, 0, 1, col), 5);
	CHECK_EQ(mainMenuStep(5, 0, 1, col), 5);
	// the strip: centred, the open cell wider by its name
	SectionStrip st = sectionStrip(8, 2, 60, 30);
	CHECK_EQ((int)st.cell.size(), 8);
	CHECK_EQ(st.cell[2].w, STRIP_CELL_W + 60);
	CHECK_EQ(std::abs(st.l2.x - (PANEL_W - (st.r2.x + st.r2.w))) <= 1, true);
	CHECK_EQ(sectionStripAt(st, st.cell[5].x + 2, st.cell[5].y + 2), 5);
}

static void testKitNewPreviewPane()
{
	using namespace lay;
	// the text layout: from 74, 44 from the sides; the cover layout: the cover at 36, 66, the column from 262
	Pane t = previewPane(false);
	CHECK_EQ(t.column.x, 44);
	CHECK_EQ(t.column.y, 74);
	CHECK_EQ(t.column.x + t.column.w, PANEL_W - 44);
	CHECK_EQ(t.cover.w, 0);
	CHECK_EQ(kitApart(t.brandTile, t.column), true);
	Pane c = previewPane(true);
	CHECK_EQ(c.cover.x, 36);
	CHECK_EQ(c.cover.y, 66);
	CHECK_EQ(c.cover.w, 196);
	CHECK_EQ(c.cover.h, 278);
	CHECK_EQ(c.column.x, 262);
	CHECK_EQ(kitApart(c.cover, c.column), true);
	CHECK_EQ(kitInside(c.cover, PANEL_W, PANEL_H) && kitInside(c.column, PANEL_W, PANEL_H), true);
	// the Theme row's swatches: eighteen in three rows of six, each row inside the column's width
	auto sw = swatches(18, t.column.x, 180);
	CHECK_EQ((int)sw.size(), 18);
	CHECK_EQ(sw[5].x + sw[5].w <= t.column.x + t.column.w, true);
	CHECK_EQ(sw[6].x, t.column.x);
	CHECK_EQ(sw[6].y, 180 + SWATCH_H + SWATCH_NAME + SWATCH_ROW_GAP);
	CHECK_EQ(sw[17].y, sw[12].y);
	CHECK_EQ(sw[12].y, 180 + 2 * (SWATCH_H + SWATCH_NAME + SWATCH_ROW_GAP));
	for (size_t i = 1; i < sw.size(); i++) CHECK_EQ(kitApart(sw[i], sw[i - 1]), true);
	CHECK_EQ(sw[1].x - sw[0].x, SWATCH_W + SWATCH_GAP);
}

static void testKitNewBookBar()
{
	using namespace lay;
	BookBar b = bookBar();
	// upright: 480 wide on the foot, about 340 tall; every piece inside the sheet, the keys 222 wide, none overlapping
	CHECK_EQ(b.box.w, BOOK_W);
	CHECK_EQ(b.box.y + b.box.h, BOOK_H);
	CHECK_EQ(b.box.h >= 320 && b.box.h <= 360, true);
	Box local{0, 0, b.box.w, b.box.h};
	Box all[] = {b.title, b.progress, b.slider, b.keys[0], b.keys[1], b.keys[2], b.keys[3], b.leave, b.hints};
	for (Box x : all) CHECK_EQ(kitInside(x, local.w, local.h), true);
	for (int i = 0; i < 4; i++)
	{
		CHECK_EQ(b.keys[i].w, 222);
		CHECK_EQ(b.keys[i].h, 60);
		CHECK_EQ(kitApart(b.keys[i], b.leave), true);
		for (int j = 0; j < i; j++) CHECK_EQ(kitApart(b.keys[i], b.keys[j]), true);
	}
	CHECK_EQ(b.leave.h, 56);
	CHECK_EQ(b.keys[1].x + b.keys[1].w, b.leave.x + b.leave.w);
	CHECK_EQ(b.slider.h, 14);
	// turned onto the panel: inside it, along the edge that is the foot as held (the left, top screen on the left)
	for (bool topLeft : {true, false})
	{
		Box p = sideways(b.box, topLeft);
		CHECK_EQ(p.w, b.box.h);
		CHECK_EQ(p.h, b.box.w);
		CHECK_EQ(kitInside(p, PANEL_W, PANEL_H), true);
		CHECK_EQ(topLeft ? p.x == 0 : p.x + p.w == PANEL_W, true);
		// every unit of a key comes back to that key upright: a touch hits what was drawn
		for (int i = 0; i < 4; i++)
		{
			Box k{b.keys[i].x + b.box.x, b.keys[i].y + b.box.y, b.keys[i].w, b.keys[i].h};
			Box pk = sideways(k, topLeft);
			int corners[4][2] = {{pk.x, pk.y}, {pk.x + pk.w - 1, pk.y}, {pk.x, pk.y + pk.h - 1}, {pk.x + pk.w - 1, pk.y + pk.h - 1}};
			for (auto& c : corners)
			{
				int ux, uy;
				uprightPoint(c[0], c[1], topLeft, ux, uy);
				CHECK_EQ(bookBarAt(b, ux, uy), i);
			}
		}
		int ux, uy;
		Box lv = sideways({b.leave.x + b.box.x, b.leave.y + b.box.y, b.leave.w, b.leave.h}, topLeft);
		uprightPoint(lv.x + lv.w / 2, lv.y + lv.h / 2, topLeft, ux, uy);
		CHECK_EQ(bookBarAt(b, ux, uy), 4);
	}
	// a point above the sheet (the page) is off it
	CHECK_EQ(bookBarAt(b, 240, 10), -1);
	CHECK_EQ(bookBarAt(b, 240, b.box.y + b.title.y + 10), 6);
	CHECK_EQ(bookBarAt(b, b.box.x + b.slider.x + 5, b.box.y + b.slider.y + 5), 5);
}

static void testKitNewAway()
{
	using namespace lay;
	// normal: the name, no dot; away: the value in its place, the dot; danger past the line
	Away n = away("Speed", "1\xC3\x97", "1\xC3\x97");
	CHECK_EQ(n.tone == AwayTone::Normal, true);
	CHECK_EQ(n.words, std::string("Speed"));
	CHECK_EQ(n.dot, false);
	Away a = away("Light", "Warm", "Off");
	CHECK_EQ(a.tone == AwayTone::Away, true);
	CHECK_EQ(a.words, std::string("Warm"));
	CHECK_EQ(a.dot, true);
	CHECK_EQ(away("Network", "Offline", "Online", true).tone == AwayTone::Danger, true);
	CHECK_EQ(awayLevel("Volume", 100, 100, 120).tone == AwayTone::Normal, true);
	CHECK_EQ(awayLevel("Volume", 110, 100, 120).tone == AwayTone::Away, true);
	CHECK_EQ(awayLevel("Volume", 140, 100, 120).tone == AwayTone::Danger, true);
	CHECK_EQ(awayLevel("Volume", 140, 100, 120).words, std::string("140%"));
	CHECK_EQ(awayLevel("Brightness", 300, 100).tone == AwayTone::Away, true);	// (no danger line)
	// the dot: 6 units in the control's top right corner, where the state chip puts it
	Box d = awayDot({100, 40, 115, 52});
	CHECK_EQ(d.w, 6);
	CHECK_EQ(d.x + d.w, 100 + 115 - AWAY_INSET);
	CHECK_EQ(d.y, 40 + AWAY_INSET);
}

static void testKitNewScreenOffWarn()
{
	using namespace lay;
	// the notice row: 52 tall, 40 above the foot, 16 from the sides; the moon and the line inside it
	ScreenOffWarn w = screenOffWarn();
	CHECK_EQ(w.row.h, 52);
	CHECK_EQ(w.row.y + w.row.h, PANEL_H - 40);
	CHECK_EQ(w.row.x, 16);
	CHECK_EQ(w.row.x + w.row.w, PANEL_W - 16);
	CHECK_EQ(kitInside(w.icon, PANEL_W, PANEL_H) && w.icon.y > w.row.y && w.icon.y + w.icon.h < w.row.y + w.row.h, true);
	CHECK_EQ(w.text.x > w.icon.x + w.icon.w && w.text.x + w.text.w < w.row.x + w.row.w, true);
	// the count: whole seconds, rounded up, never 0
	CHECK_EQ(screenOffWords(5000), std::string("Screen off in 5 s"));
	CHECK_EQ(screenOffWords(4001), std::string("Screen off in 5 s"));
	CHECK_EQ(screenOffWords(1), std::string("Screen off in 1 s"));
	CHECK_EQ(screenOffWords(0), std::string("Screen off in 1 s"));
}

static void testQuickPanel()
{
	using namespace lay;
	// the handheld's usual six: two level rows (Volume, Brightness), three switch tiles, Quit. The panel
	// fills the height above the hint bar exactly, its rows at their full 52
	QuickPanel q = quickPanel(2, 3, 1, true);
	CHECK_EQ(q.box.x, QUICK_SIDE);
	CHECK_EQ(q.box.w, QUICK_W);
	CHECK_EQ(q.box.y, 0);
	CHECK_EQ(q.box.y + q.box.h, PANEL_H - HINTS_H);
	CHECK_EQ(q.rowH, QUICK_ROW_H);
	CHECK_EQ((int)q.level.size(), 2);
	CHECK_EQ((int)q.tile.size(), 3);
	// the title line, then 8 apart the Now playing block, the panel's lead: the art 56 at its left, Previous
	// 52 / Play 68 / Next 52 (56 tall) at its right, the words' column between them with the progress line
	// along its foot, nothing over anything else
	CHECK_EQ(q.title.y, q.box.y + QUICK_PAD);
	CHECK_EQ(q.title.h, QUICK_TITLE_H);
	CHECK_EQ(q.now.y, q.title.y + q.title.h + QUICK_GAP);
	CHECK_EQ(q.now.h, QUICK_NOW_H);
	CHECK_EQ(q.nowArt.x, q.now.x + SP8);
	CHECK_EQ(q.nowArt.w, QUICK_NOW_ART);
	CHECK_EQ(q.nowArt.h, QUICK_NOW_ART);
	CHECK_EQ(q.nowArt.y + q.nowArt.h, q.now.y + q.now.h - SP8);
	CHECK_EQ(q.nowPlay.h >= 44 && q.nowPrev.h >= 44 && q.nowNext.h >= 44, true);
	CHECK_EQ(q.nowPlay.w > q.nowPrev.w, true);
	CHECK_EQ(q.nowText.x, q.nowArt.x + q.nowArt.w + SP12);
	CHECK_EQ(q.nowText.x + q.nowText.w, q.nowPrev.x - SP12);
	CHECK_EQ(q.nowLine.x, q.nowText.x);
	CHECK_EQ(q.nowLine.w, q.nowText.w);
	CHECK_EQ(q.nowLine.y + q.nowLine.h, q.nowArt.y + q.nowArt.h);
	CHECK_EQ(kitApart(q.nowArt, q.nowText), true);
	CHECK_EQ(kitApart(q.nowText, q.nowPrev), true);
	// the block is the tallest thing in the panel after its rows' sum: taller than a row, a tile or Quit
	CHECK_EQ(QUICK_NOW_H > QUICK_ROW_H && QUICK_NOW_H > QUICK_TILE_H && QUICK_NOW_H > QUICK_TITLE_H, true);
	CHECK_EQ(q.nowNext.x + q.nowNext.w, q.now.x + q.now.w - SP8);
	CHECK_EQ(q.nowPlay.x, q.nowNext.x - SP8 - 68);
	CHECK_EQ(q.nowPrev.x, q.nowPlay.x - SP8 - 52);
	Box inBlock[] = {q.nowArt, q.nowPrev, q.nowPlay, q.nowNext, q.nowText, q.nowLine};
	for (Box b : inBlock)
		CHECK_EQ(b.x >= q.now.x && b.y >= q.now.y && b.x + b.w <= q.now.x + q.now.w && b.y + b.h <= q.now.y + q.now.h, true);
	Box block[] = {q.title, q.now, q.nowArt, q.nowPrev, q.nowPlay, q.nowNext, q.quit};
	for (Box b : block) CHECK_EQ(kitInside(b, q.box.x + q.box.w, q.box.y + q.box.h) && b.x >= q.box.x && b.y >= q.box.y, true);
	CHECK_EQ(kitApart(q.title, q.now), true);
	CHECK_EQ(kitApart(q.now, q.level[0].row), true);
	for (int i = 0; i < 2; i++)
	{
		const QuickLevel& l = q.level[i];
		CHECK_EQ(l.row.h, QUICK_ROW_H);
		if (i) CHECK_EQ(l.row.y, q.level[i - 1].row.y + QUICK_ROW_H + QUICK_GAP);
		// − and + 56 x 44 beside the bar, the number 48 at the row's right, the bar between them: a touch
		// in it (the caller adds its slack) grabs the level
		CHECK_EQ(l.minus.w, QUICK_STEP_W);
		CHECK_EQ(l.minus.h, QUICK_STEP_H);
		CHECK_EQ(l.plus.w, QUICK_STEP_W);
		CHECK_EQ(l.plus.h, QUICK_STEP_H);
		CHECK_EQ(l.number.x + l.number.w, l.row.x + l.row.w - SP12);
		CHECK_EQ(l.plus.x + l.plus.w, l.number.x - SP8);
		CHECK_EQ(l.bar.x, l.minus.x + QUICK_STEP_W + SP8);
		CHECK_EQ(l.bar.x + l.bar.w, l.plus.x - SP8);
		CHECK_EQ(l.bar.y, l.row.y);
		CHECK_EQ(l.bar.h, l.row.h);
		// the touch boxes: a finger on − , on the bar and on + each finds its own piece, and the label and
		// the icon are the row's left
		CHECK_EQ(l.minus.hit(l.minus.x + 2, l.row.y + l.row.h / 2), true);
		CHECK_EQ(l.bar.hit(l.bar.x + l.bar.w / 2, l.row.y + l.row.h / 2), true);
		CHECK_EQ(l.plus.hit(l.plus.x + 2, l.row.y + l.row.h / 2), true);
		CHECK_EQ(l.bar.hit(l.plus.x + 2, l.row.y + l.row.h / 2), false);
		CHECK_EQ(l.icon.x, l.row.x + 12);
		CHECK_EQ(l.label.x, l.row.x + 36);
		CHECK_EQ(l.label.w, QUICK_LABEL_W);
	}
	// the tiles: two to a row, the third below the first, all as wide as the column
	CHECK_EQ(q.tile[0].y, q.tile[2].y - QUICK_TILE_H - QUICK_TILE_GAP);
	CHECK_EQ(q.tile[0].h, QUICK_TILE_H);
	CHECK_EQ(q.tile[0].x, q.box.x + QUICK_PAD);
	CHECK_EQ(q.tile[0].w + q.tile[1].w + QUICK_TILE_GAP, q.box.w - 2 * QUICK_PAD);
	CHECK_EQ(q.tile[1].x, q.tile[0].x + q.tile[0].w + QUICK_TILE_GAP);
	CHECK_EQ(q.tile[2].x, q.tile[0].x);
	CHECK_EQ(kitApart(q.tile[0], q.tile[1]), true);
	CHECK_EQ(kitApart(q.tile[0], q.tile[2]), true);
	// the Web tile's own key: a 40 x 40 chevron key inside the tile, clear of its switch (the tile's last
	// 52) and of its neighbours, so a tap on it is not a tap on the tile
	CHECK_EQ(q.webKey.w, 40);
	CHECK_EQ(q.webKey.h, 40);
	CHECK_EQ(q.webKey.x + q.webKey.w, q.tile[1].x + q.tile[1].w - SP12 - 40 - SP8);
	CHECK_EQ(q.webKey.y, q.tile[1].y + (QUICK_TILE_H - 40) / 2);
	CHECK_EQ(kitApart(q.webKey, q.tile[0]), true);
	// the tile's name keeps its room beside it: the icon's 46, the key's 48 and the switch's 52 are all the
	// tile's label loses of its 276
	CHECK_EQ(q.webKey.x - SP8 - (q.tile[1].x + 46), 122);
	// Quit: 46 at the panel's foot, 8 under the last tile
	CHECK_EQ(q.quit.h, QUICK_QUIT_H);
	CHECK_EQ(q.quit.y, q.box.y + q.box.h - QUICK_PAD - QUICK_QUIT_H);
	CHECK_EQ(q.quit.y - QUICK_GAP, q.tile[2].y + q.tile[2].h);
	// the handheld's seven (the screens' brightness split into Top and Bottom): the level rows share what
	// is left — never under 24 — so the block, the tiles and Quit keep their size, and it still fits
	QuickPanel seven = quickPanel(3, 3, 1, true);
	CHECK_EQ(seven.rowH < QUICK_ROW_H, true);
	CHECK_EQ(seven.rowH >= QUICK_MIN_ROW, true);
	CHECK_EQ(seven.box.y + seven.box.h, PANEL_H - HINTS_H);
	CHECK_EQ(seven.tile[0].h, QUICK_TILE_H);
	CHECK_EQ(seven.quit.h, QUICK_QUIT_H);
	CHECK_EQ(seven.now.h, QUICK_NOW_H);
	CHECK_EQ(seven.level[2].row.y + seven.level[2].row.h + QUICK_GAP, seven.tile[0].y);
	// fewer pieces: the panel is as tall as what it holds and centred; a lone tile takes the whole row
	QuickPanel few = quickPanel(2, 1, -1, false);
	CHECK_EQ(few.rowH, QUICK_ROW_H);
	CHECK_EQ(few.box.y + few.box.h < PANEL_H - HINTS_H, true);
	CHECK_EQ(few.box.y, (PANEL_H - HINTS_H - few.box.h) / 2);
	CHECK_EQ(few.tile[0].w, few.box.w - 2 * QUICK_PAD);
	CHECK_EQ(few.webKey.w, 0);
	QuickPanel none = quickPanel(0, 2, -1, false);
	CHECK_EQ((int)none.level.size(), 0);
	CHECK_EQ(none.now.y + none.now.h + QUICK_GAP, none.tile[0].y);
	CHECK_EQ(kitApart(none.now, none.tile[0]), true);
}

static void testSessionNextPlace()
{
	Session s;
	CHECK_EQ(nextPlace(s), NEXT_NONE);	// nothing plays
	s.queue = {"/a", "/b", "/c"};
	s.index = 0;
	CHECK_EQ(nextPlace(s), 1);
	s.index = 2;
	CHECK_EQ(nextPlace(s), NEXT_NONE);	// In order, at the last one
	CHECK_EQ(hasNext(s), false);
	s.loop = SESSION_LOOP_ALL;
	CHECK_EQ(nextPlace(s), 0);	// a Loop: round
	s.loop = SESSION_LOOP_ONE;
	CHECK_EQ(nextPlace(s), 0);	// (Next under Loop one moves on: only an end repeats)
	s.index = 1;
	CHECK_EQ(nextPlace(s), 2);
	// Shuffle: along the hidden order, whatever the list's own
	s.loop = SESSION_LOOP_OFF;
	s.shuffle = true;
	s.order = {1, 0, 2};
	CHECK_EQ(nextPlace(s), 0);
	s.index = 0;
	CHECK_EQ(nextPlace(s), 2);
	s.index = 2;
	CHECK_EQ(nextPlace(s), NEXT_ROUND);	// the round's end: a new one, not drawn yet
	CHECK_EQ(hasNext(s), true);
	// one item: Next has nowhere else, in any mode
	Session one;
	one.queue = {"/a"};
	one.index = 0;
	CHECK_EQ(nextPlace(one), NEXT_NONE);
	one.loop = SESSION_LOOP_ALL;
	CHECK_EQ(nextPlace(one), NEXT_NONE);
	one.shuffle = true;
	one.order = {0};
	CHECK_EQ(nextPlace(one), NEXT_NONE);
	// and it agrees with Step wherever Step moves within the list: stepped, the item is the one it named
	for (int loop : {SESSION_LOOP_OFF, SESSION_LOOP_ALL, SESSION_LOOP_ONE})
		for (int at = 0; at < 3; at++)
		{
			Session q;
			q.queue = {"/a", "/b", "/c"};
			q.index = at;
			q.loop = loop;
			q.out = q.pref = handheldOut();
			int want = nextPlace(q);
			Intent st;
			st.type = IntentType::Step;
			st.n = 1;
			st.origin = "hh";
			st.seq = 1;
			st.basis = q.v;
			Result r = apply(q, st, 1000);
			CHECK_EQ(r.s.index, want == NEXT_NONE ? at : want);
		}
}

static void testSessionNamed()
{
	{
		// paused, Next and Previous play: a step asks to hear that one (the owner, 2026-11-19)
		Sim m;
		m.open(3, 0);
		m.loaded();
		m.toggle();
		CHECK_EQ(m.s.playing, false);
		m.step(1);
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.playing, true);
		m.loaded();
		m.toggle();
		m.step(-1);
		CHECK_EQ(m.s.index, 0);
		CHECK_EQ(m.s.playing, true);
	}
	{
		// the handheld can't play a file: picked, it stops there with its error; reached by Next, Previous or an
		// end, it's skipped with a note (a folder's Up next never stalls on one); a list none of which plays stops
		Sim m;
		m.open(4, 0);
		CHECK_EQ(m.s.picked, true);
		m.report(IntentType::CantPlay, "hh", m.s.load);
		CHECK_EQ(m.s.index, 0);
		CHECK_EQ(m.s.error.empty(), false);
		m.step(1);
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.picked, false);
		m.fx.clear();
		m.report(IntentType::CantPlay, "hh", m.s.load);
		CHECK_EQ(m.s.index, 2);
		CHECK_EQ(m.s.error.empty() && m.s.playing, true);
		CHECK_EQ(m.count(Effect::Note, m.fx), 1);
		m.loaded();
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.index, 3);
		m.report(IntentType::CantPlay, "hh", m.s.load);	// the last one, reached by an end: the list finishes
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.ended.index, 3);
		Sim none;
		none.open(3, 0);
		none.step(1);
		for (int k = 0; k < 4 && none.s.index >= 0; k++) none.report(IntentType::CantPlay, "hh", none.s.load);
		CHECK_EQ(none.s.index < 0 || !none.s.error.empty(), true);	// each tried once at most, never round for ever
	}
	{
		// the network drops a file on the handheld: no skipping (the next would fail the same way); it stops there
		// with the error, and Play loads it again from where it stopped
		Sim m;
		m.open(3, 0);
		m.step(1);
		m.loaded();
		m.report(IntentType::Pos, "hh", m.s.load, 42);
		Intent lost = m.mk(IntentType::CantPlay);
		lost.load = m.s.load;
		lost.reason = "net";
		m.go(lost);
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.error, std::string("net"));
		CHECK_EQ(m.s.playing, false);
		m.fx.clear();
		m.go(m.mk(IntentType::Play));
		CHECK_EQ(m.s.error.empty() && m.s.playing && m.s.index == 1, true);
		bool again = false;
		for (auto& e : m.fx)
			if (e.kind == Effect::HhLoad && e.path == "/m/01.mp4" && std::fabs(e.t - 42) < 0.5) again = true;
		CHECK_EQ(again, true);
	}
	{
		// stop on handheld keeps the browser as the output for the next open
		Sim m;
		m.open(5, 1, "tabA");
		m.loaded();
		m.go(m.mk(IntentType::Stop));
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		m.fx.clear();
		m.open(5, 3);	// picked on the handheld
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 0);
		CHECK_EQ(m.fx.size() > 0 && m.fx[0].kind == Effect::HhLoad && m.fx[0].hold, true);
	}
	{
		// open from the handheld with pref=browser goes to the browser; from the page with pref=handheld, the handheld
		Sim m;
		m.output(browserOut("tabA"), "tabA", m.s.v);	// the switch, with nothing playing
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		m.open(4, 0);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		Sim h;
		Intent o = h.mk(IntentType::Open, "tabA");
		o.queue = {"/m/a.mp4", "/m/b.mp4"};
		h.go(o);
		CHECK_EQ(h.s.out, handheldOut());
		CHECK_EQ(h.count(Effect::HhPlay, h.fx), 1);
	}
	{
		// stop, the end of the list, a photo, a file the browser can't play, a pause: pref stays the browser
		Sim m;
		m.open(2, 0, "tabA");
		m.loaded();
		m.toggle("tabA");
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		Intent park = m.mk(IntentType::PhotoPark);
		m.go(park);
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		m.report(IntentType::CantPlay, "tabA", m.s.load);	// can't play it after all: skipped, the next one in the browser
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		Intent no = m.mk(IntentType::Open);
		no.queue = {"/m/x.mkv", "/m/y.mkv"};
		no.browserCan = false;
		m.go(no);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		m.step(1);
		m.loaded();
		m.report(IntentType::Ended, outOrigin(m.s), m.s.load);	// the end of the list
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		m.open(3, 0);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		// only SetOutput moves it
		m.output(handheldOut(), "tabA", m.s.v);
		CHECK_EQ(m.s.pref, handheldOut());
		m.go(m.mk(IntentType::Stop));
		m.open(3, 0);
		CHECK_EQ(m.s.out, handheldOut());
	}
	{
		// fast Next x15 Prev x7 ends at +8, reports arriving shuffled; one HhLoad per pass
		for (int browser = 0; browser < 2; browser++)
		{
			Sim m;
			m.open(30, 3, browser ? "tabA" : "");
			m.loaded();
			m.fx.clear();
			std::vector<uint64_t> loads;
			for (int k = 0; k < 15; k++) { m.step(1); loads.push_back(m.s.load); }
			for (int k = 0; k < 7; k++) { m.step(-1); loads.push_back(m.s.load); }
			std::vector<Effect> pass = m.fx;
			// the renderer's Loaded for older loads, in any order: all dropped
			for (int k = (int)loads.size() - 2; k >= 0; k -= 3)
				CHECK_EQ(m.report(IntentType::Loaded, browser ? "tabA" : "hh", loads[k]).reject, std::string("stale-report"));
			CHECK_EQ(m.s.index, 11);
			std::vector<Effect> run = coalesce(pass);
			CHECK_EQ(m.count(Effect::HhLoad, run), 1);
			for (auto& e : run)
				if (e.kind == Effect::HhLoad) { CHECK_EQ(e.path, std::string("/m/11.mp4")); CHECK_EQ(e.hold, browser == 1); }
			CHECK_EQ(m.loaded().reject, std::string(""));
		}
	}
	{
		// two Next in one loop pass both count
		Sim m;
		m.open(10, 0);
		m.step(1);
		m.step(1);
		CHECK_EQ(m.s.index, 2);
	}
	{
		// Next while the held copy loads goes to the page's session, never unpauses mpv (I2)
		Sim m;
		m.open(10, 2, "tabA");
		m.fx.clear();
		m.step(1);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.s.index, 3);
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 0);
		CHECK_EQ(m.fx.size() > 0 && m.fx[0].kind == Effect::HhLoad && m.fx[0].hold, true);
	}
	{
		// late browser-pos for the previous file is dropped / reordered Loaded from an older load is dropped
		Sim m;
		m.open(10, 0, "tabA");
		m.loaded();
		uint64_t first = m.s.load;
		m.report(IntentType::Pos, "tabA", first, 50);
		m.step(1);
		CHECK_EQ(m.report(IntentType::Pos, "tabA", first, 60).reject, std::string("stale-report"));
		CHECK_EQ(m.s.pos, 0.0);
		CHECK_EQ(m.report(IntentType::Loaded, "tabA", first).reject, std::string("stale-report"));
		CHECK_EQ(m.s.loaded, false);
	}
	{
		// A x3 from playing ends paused; a toggle seen twice (dup seq) flips once
		Sim m;
		m.open(3, 0);
		m.loaded();
		m.toggle();
		m.toggle();
		m.toggle();
		CHECK_EQ(m.s.playing, false);
		Intent play = m.mk(IntentType::Play, "tabA");
		m.go(play);
		uint64_t v = m.s.v;
		Result again = m.go(play);
		CHECK_EQ(again.dup, true);
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.v, v);
	}
	{
		// stop right after play from a never-played file keeps playing (9434cb7)
		Sim m;
		m.open(5, 1, "tabA");
		uint64_t seen = m.s.v;	// what the page saw
		m.output(handheldOut(), "tabA", seen, 12);
		Intent play = m.mk(IntentType::Play, "tabA");
		play.basis = seen;
		m.go(play);
		Intent stop = m.mk(IntentType::Stop, "tabA");
		stop.basis = seen;	// the page's trailing stop, aimed at the browser's playing
		CHECK_EQ(m.go(stop).reject, std::string("stale"));
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.out, handheldOut());
	}
	{
		// handoff to the handheld of a file it only held keeps playing there (ao-reload on the first HhPlay)
		Sim m;
		m.open(5, 1, "tabA");
		m.loaded();
		m.fx.clear();
		m.output(handheldOut(), "tabA", m.s.v, 42);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.pos, 42.0);
		bool reload = false;
		for (auto& e : m.fx) reload |= e.kind == Effect::HhPlay && e.aoReload;
		CHECK_EQ(reload, true);
		CHECK_EQ(m.loaded().reject, std::string(""));	// the handheld is the one that reports now
	}
	{
		// tracks survive browser→handheld→browser (renderer counts differ); an unplayable audio pick plays the default
		// in the browser and comes back on the handheld
		Sim m;
		m.open(5, 0, "tabA");
		Intent a = m.mk(IntentType::SetAudio, "tabA");
		a.audio = {2, 3, "jpn", "Japanese (DTS 5.1)", false, true};
		m.go(a);
		Intent sb = m.mk(IntentType::SetSub, "tabA");
		sb.sub = {1, 2, "eng", "English [ASS]", true, true};
		m.go(sb);
		m.output(handheldOut(), "tabA", m.s.v);
		std::vector<TrackInfo> hhAudio = {{"eng", "English (AAC)"}, {"eng", "Commentary"}, {"jpn", "Japanese (DTS 5.1)"}};
		std::vector<TrackInfo> hhSubs = {{"eng", "English"}, {"fre", "French"}, {"spa", "Spanish"}, {"eng", "English [ASS]", true}};
		CHECK_EQ(matchTrack(m.s.audio, hhAudio), 2);
		CHECK_EQ(matchTrack(m.s.sub, hhSubs), 3);
		m.output(browserOut("tabA"), "hh", m.s.v);
		CHECK_EQ(m.s.audio.ord, 2);
		CHECK_EQ(m.s.sub.label, std::string("English [ASS]"));
		std::vector<TrackInfo> chromeAudio = hhAudio;
		chromeAudio[2].playable = false;
		CHECK_EQ(matchTrack(m.s.audio, chromeAudio), MATCH_DEFAULT);
		std::vector<TrackInfo> pageSubs = {{"eng", "English [ASS]", true}};
		CHECK_EQ(matchTrack(m.s.sub, pageSubs), 0);
		m.output(handheldOut(), "tabA", m.s.v);
		CHECK_EQ(matchTrack(m.s.audio, hhAudio), 2);
		CHECK_EQ(matchTrack(TrackPick(), hhAudio), MATCH_DEFAULT);
		TrackPick off;
		off.set = true;
		CHECK_EQ(matchTrack(off, hhSubs), MATCH_OFF);
		TrackPick byLang;
		byLang.set = true;
		byLang.ord = 5;
		byLang.lang = "FRE";
		CHECK_EQ(matchTrack(byLang, hhSubs), 1);
	}
	{
		// photo over music keeps the browser's song
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.fx.clear();
		m.go(m.mk(IntentType::PhotoPark));
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.parked, false);
		CHECK_EQ(m.count(Effect::HhPhoto, m.fx), 1);
	}
	{
		// photo over music on the handheld parks and resumes at its place
		Sim m;
		m.open(5, 0);
		m.loaded();
		m.report(IntentType::Pos, "hh", m.s.load, 42);
		Intent park = m.mk(IntentType::PhotoPark);
		park.hasT = true;
		park.t = 42;
		m.go(park);
		CHECK_EQ(m.s.parked, true);
		CHECK_EQ(m.s.playing, false);
		m.now += 60000;
		CHECK_EQ(posNow(m.s, m.now), 42.0);
		CHECK_EQ(m.report(IntentType::Pos, "hh", m.s.load, 50).reject, std::string("parked"));
		m.fx.clear();
		uint64_t load = m.s.load;
		m.go(m.mk(IntentType::PhotoResume));
		CHECK_EQ(m.s.parked, false);
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.load, load + 1);
		CHECK_EQ(m.fx.size() == 2 && m.fx[0].kind == Effect::HhLoad && m.fx[0].t == 42.0 && m.fx[1].kind == Effect::HhPlay, true);
	}
	{
		// a song's Prev: ≥5 s restarts, <5 s goes back, a burst from 7 s restarts then n-1, on the first <5 s rejects
		Sim m;
		m.open(10, 5);
		m.loaded(true);
		m.report(IntentType::Pos, "hh", m.s.load, 7);
		uint64_t seekN = m.s.seekN;
		m.step(-1);
		CHECK_EQ(m.s.index, 5);
		CHECK_EQ(m.s.seekN, seekN + 1);
		CHECK_EQ(m.s.pos, 0.0);
		m.now += 3000;
		m.step(-1);
		CHECK_EQ(m.s.index, 4);
		m.loaded(true);
		m.report(IntentType::Pos, "hh", m.s.load, 7);
		m.step(-3);
		CHECK_EQ(m.s.index, 2);
		Sim f;
		f.open(10, 0);
		f.loaded(true);
		f.now += 2000;
		f.fx.clear();
		CHECK_EQ(f.step(-1).reject, std::string("first"));
		CHECK_EQ(f.said("This is the first one"), true);
		CHECK_EQ(f.s.index, 0);
	}
	{
		// a song 6 s in restarts; 2 s in goes to the one before (the two sides of RESTART_S)
		Sim six;
		six.open(3, 1);
		six.loaded(true);
		six.report(IntentType::Pos, "hh", six.s.load, 6);
		six.step(-1);
		CHECK_EQ(six.s.index, 1);
		CHECK_EQ(six.s.pos, 0.0);
		CHECK_EQ(six.s.seekN, 1u);
		Sim two;
		two.open(3, 1);
		two.loaded(true);
		two.report(IntentType::Pos, "hh", two.s.load, 2);
		two.step(-1);
		CHECK_EQ(two.s.index, 0);
		CHECK_EQ(two.s.seekN, 0u);
	}
	{
		// a video's Prev always goes to the one before, 6 s in or 2 s in (never back to its own start); on the first
		// one it does nothing (no restart, no wrap) unless Repeat all is on, which wraps to the last as it always did
		Sim six;
		six.open(3, 1);
		six.loaded();
		six.report(IntentType::Pos, "hh", six.s.load, 6);
		six.step(-1);
		CHECK_EQ(six.s.index, 0);
		CHECK_EQ(six.s.seekN, 0u);
		Sim two;
		two.open(3, 1);
		two.loaded();
		two.report(IntentType::Pos, "hh", two.s.load, 2);
		two.step(-1);
		CHECK_EQ(two.s.index, 0);
		Sim first;
		first.open(3, 0);
		first.loaded();
		first.report(IntentType::Pos, "hh", first.s.load, 6);
		CHECK_EQ(first.step(-1).reject, std::string("first"));
		CHECK_EQ(first.s.index, 0);
		CHECK_EQ(first.s.seekN, 0u);
		CHECK_EQ(first.said("This is the first one"), true);
		CHECK_EQ(first.s.pos, 6.0);
		Sim all;
		all.open(3, 0);
		Intent l = all.mk(IntentType::SetLoop);
		l.loop = SESSION_LOOP_ALL;
		all.go(l);
		all.loaded();
		all.report(IntentType::Pos, "hh", all.s.load, 6);
		all.step(-1);
		CHECK_EQ(all.s.index, 2);
		CHECK_EQ(all.s.pos, 0.0);
		CHECK_EQ(all.s.seekN, 0u);
	}
	{
		// end of list stops, says Finished; loop one restarts; loop all wraps both ways
		Sim m;
		m.open(3, 2);
		m.loaded();
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(m.said("Finished"), true);
		Sim one;
		one.open(3, 1);
		Intent l = one.mk(IntentType::SetLoop);
		l.loop = SESSION_LOOP_ONE;
		one.go(l);
		one.loaded();
		uint64_t seekN = one.s.seekN;
		one.report(IntentType::Ended, "hh", one.s.load);
		CHECK_EQ(one.s.index, 1);
		CHECK_EQ(one.s.seekN, seekN + 1);
		Sim all;
		all.open(3, 2);
		l = all.mk(IntentType::SetLoop);
		l.loop = SESSION_LOOP_ALL;
		all.go(l);
		all.loaded();
		all.report(IntentType::Ended, "hh", all.s.load);
		CHECK_EQ(all.s.index, 0);
		all.step(-1);
		CHECK_EQ(all.s.index, 2);
		all.step(1);
		CHECK_EQ(all.s.index, 0);
	}
	{
		// the end of a song list: the song stays loaded, back at its start, paused (A, the power key or a page's Play
		// plays it again from the start). Nothing reloads, nothing unloads, the place is its start, and no list is
		// left for the pages' finished view. A video's list still stops (the case above)
		Sim m;
		m.open(3, 2);
		Intent l = m.mk(IntentType::Loaded);
		l.load = m.s.load;
		l.dur = 100;
		l.audioOnly = true;
		m.go(l);
		m.report(IntentType::Pos, "hh", m.s.load, 97.5);
		uint64_t load = m.s.load, v = m.s.v, seekN = m.s.seekN;
		m.fx.clear();
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.index, 2);
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(m.s.pos, 0.0);
		CHECK_EQ(m.s.load, load);
		CHECK_EQ(m.s.seekN, seekN + 1);
		CHECK_EQ(m.s.ended.index, -1);
		CHECK_EQ(m.s.v, v + 1);
		CHECK_EQ(m.count(Effect::HhSeek, m.fx), 1);
		CHECK_EQ(m.count(Effect::HhPause, m.fx), 1);
		CHECK_EQ(m.count(Effect::HhUnload, m.fx), 0);
		CHECK_EQ(m.said("Finished"), false);
		CHECK_EQ(sessionJson(m.s, m.now, [](const std::string& p) { return p; }).find("\"ended\":null") != std::string::npos, true);
		// (its file's end heard again before the seek lands: nothing more)
		m.fx.clear();
		v = m.s.v;
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.v, v);
		CHECK_EQ(m.fx.size(), 0);
		// A: from the start, the same load (no reload), playing
		m.fx.clear();
		m.go(m.mk(IntentType::Play));
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.pos, 0.0);
		CHECK_EQ(m.s.load, load);
		CHECK_EQ(m.count(Effect::HhLoad, m.fx), 0);
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 1);
		// a single song (no list after it) the same
		Sim one;
		one.open(1, 0);
		l = one.mk(IntentType::Loaded);
		l.load = one.s.load;
		l.dur = 30;
		l.audioOnly = true;
		one.go(l);
		one.report(IntentType::Ended, "hh", one.s.load);
		CHECK_EQ(one.s.index, 0);
		CHECK_EQ(one.s.playing, false);
		CHECK_EQ(one.s.pos, 0.0);
		// a page as the output: the same end state in the session, and the page's element follows it (seek 0, paused);
		// nothing of the handheld's
		Sim p;
		p.open(2, 1, "tabA");
		l = p.mk(IntentType::Loaded, "tabA");
		l.load = p.s.load;
		l.dur = 100;
		l.audioOnly = true;
		p.go(l);
		p.fx.clear();
		l = p.mk(IntentType::Ended, "tabA");
		l.load = p.s.load;
		p.go(l);
		CHECK_EQ(p.s.index, 1);
		CHECK_EQ(p.s.playing, false);
		CHECK_EQ(p.s.pos, 0.0);
		CHECK_EQ(p.count(Effect::HhSeek, p.fx) + p.count(Effect::HhPause, p.fx) + p.count(Effect::HhUnload, p.fx), 0);
		// Loop one and Loop all keep their own ways (the case above); a song mid-list ends as any item: the next one
		// plays, from its start, in a new load (nothing of the song that ended is paused or sought)
		Sim mid;
		mid.open(3, 0);
		l = mid.mk(IntentType::Loaded);
		l.load = mid.s.load;
		l.dur = 100;
		l.audioOnly = true;
		mid.go(l);
		uint64_t midLoad = mid.s.load;
		mid.fx.clear();
		mid.report(IntentType::Ended, "hh", mid.s.load);
		CHECK_EQ(mid.s.index, 1);
		CHECK_EQ(mid.s.playing, true);
		CHECK_EQ(mid.s.pos, 0.0);
		CHECK_EQ(mid.s.load > midLoad, true);
		CHECK_EQ(mid.count(Effect::HhLoad, mid.fx), 1);
		CHECK_EQ(mid.count(Effect::HhPause, mid.fx) + mid.count(Effect::HhSeek, mid.fx) + mid.count(Effect::HhUnload, mid.fx), 0);
	}
	{
		// the end of a list keeps it (the pages offer it again); Stop puts it away; a pick, a Step-free Open, clears it
		Sim m;
		m.open(3, 2, "tabA");
		m.report(IntentType::Loaded, "tabA", m.s.load);
		Intent e = m.mk(IntentType::Ended, "tabA");
		e.load = m.s.load;
		m.go(e);
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.ended.index, 2);
		CHECK_EQ(m.s.ended.queue.size(), (size_t)3);
		CHECK_EQ(m.s.ended.source.title, std::string("Films"));
		CHECK_EQ(m.s.ended.dur, 100.0);
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		std::string js = sessionJson(m.s, m.now, [](const std::string& p) { return "0" + p; });
		CHECK_EQ(js.find("\"ended\":{\"queue\":[\"0/m/00.mp4\",\"0/m/01.mp4\",\"0/m/02.mp4\"],\"index\":2") != std::string::npos, true);
		// (its last item not served: nothing to show)
		js = sessionJson(m.s, m.now, [](const std::string& p) { return p == "/m/02.mp4" ? std::string() : "0" + p; });
		CHECK_EQ(js.find("\"ended\":null") != std::string::npos, true);
		// Next / Play / Seek have nothing to act on; the switch of output keeps it
		CHECK_EQ(m.step(1).reject, std::string("nothing"));
		CHECK_EQ(m.go(m.mk(IntentType::Play)).reject, std::string("nothing"));
		m.output(handheldOut(), "tabA", m.s.v);
		CHECK_EQ(m.s.ended.index, 2);
		// a row of it played again: an Open, and the finished list is gone
		Intent o = m.mk(IntentType::Open, "tabA");
		o.queue = m.s.ended.queue;
		o.index = 1;
		o.source = m.s.ended.source;
		m.go(o);
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.ended.index, -1);
		CHECK_EQ(m.s.playing, true);
		// to its end again, then Stop: nothing playing, nothing offered; a second Stop has nothing to do
		m.loaded();
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.index, 2);
		m.loaded();
		m.report(IntentType::Ended, "hh", m.s.load);
		CHECK_EQ(m.s.ended.index, 2);
		uint64_t v = m.s.v;
		CHECK_EQ(m.go(m.mk(IntentType::Stop, "tabA")).reject, std::string(""));
		CHECK_EQ(m.s.ended.index, -1);
		CHECK_EQ(m.s.v, v + 1);
		CHECK_EQ(m.go(m.mk(IntentType::Stop)).reject, std::string("nothing"));
		js = sessionJson(m.s, m.now, [](const std::string& p) { return p; });
		CHECK_EQ(js.find("\"ended\":null") != std::string::npos, true);
		// Stop of a list still playing: no finished list (Stop means stop)
		Sim st;
		st.open(2, 1);
		st.loaded();
		st.go(st.mk(IntentType::Stop));
		CHECK_EQ(st.s.ended.index, -1);
		// a loop never ends a list; an Ended in the middle steps on
		Sim mid;
		mid.open(3, 0);
		mid.loaded();
		mid.report(IntentType::Ended, "hh", mid.s.load);
		CHECK_EQ(mid.s.index, 1);
		CHECK_EQ(mid.s.ended.index, -1);
		// a file of the finished list deleted: left out (the index follows); its last item deleted: gone
		Sim g;
		g.open(4, 3);
		g.loaded();
		g.report(IntentType::Ended, "hh", g.s.load);
		Intent fg = g.mk(IntentType::FileGone);
		fg.path = "/m/01.mp4";
		g.go(fg);
		CHECK_EQ(g.s.ended.queue.size(), (size_t)3);
		CHECK_EQ(g.s.ended.index, 2);
		CHECK_EQ(g.s.ended.queue[2], std::string("/m/03.mp4"));
		fg = g.mk(IntentType::FileGone);
		fg.path = "/m/03.mp4";
		g.go(fg);
		CHECK_EQ(g.s.ended.index, -1);
		CHECK_EQ(g.s.ended.queue.empty(), true);
	}
	{
		// Shuffle (§14): a hidden order from the item (the queue as it is), Next along it and Previous back, each item
		// once a round; with Loop all a new round, with Loop off the end; independent of Loop; a new list keeps it
		Sim m;
		Intent on = m.mk(IntentType::SetShuffle);
		on.on = true;
		on.rnd = 42;
		CHECK_EQ(m.go(on).reject, std::string(""));	// (nothing playing: the mode for the next list)
		CHECK_EQ(m.s.shuffle, true);
		CHECK_EQ(m.s.order.empty(), true);
		auto openR = [&](Sim& x, int count, int index, uint64_t rnd) {
			Intent i = x.mk(IntentType::Open);
			for (int k = 0; k < count; k++) { char p[32]; snprintf(p, sizeof p, "/m/%02d.mp3", k); i.queue.push_back(p); }
			i.index = index;
			i.rnd = rnd;
			return x.go(i);
		};
		openR(m, 6, 2, 7);
		CHECK_EQ(m.s.index, 2);	// the item picked plays first
		CHECK_EQ(m.s.queue[0], std::string("/m/00.mp3"));	// the queue keeps its order
		CHECK_EQ(m.s.order.size(), (size_t)6);
		CHECK_EQ(m.s.order[0], 2);
		std::string js = sessionJson(m.s, m.now, [](const std::string& p) { return p; });
		CHECK_EQ(js.find("\"shuffle\":true") != std::string::npos, true);
		// to the end of a round: every item once, then (Loop off) the end, as In order
		std::set<int> seen = {m.s.index};
		std::vector<int> played = {m.s.index};
		for (int k = 0; k < 5; k++)
		{
			m.loaded();
			Intent e = m.mk(IntentType::Ended);
			e.load = m.s.load;
			e.rnd = 100 + k;
			m.go(e);
			seen.insert(m.s.index);
			played.push_back(m.s.index);
		}
		CHECK_EQ(seen.size(), (size_t)6);
		CHECK_EQ(played == m.s.order, true);
		// Previous goes back in it, Next forward again
		m.step(-1);
		CHECK_EQ(m.s.index, played[4]);
		m.step(1);
		CHECK_EQ(m.s.index, played[5]);
		CHECK_EQ(hasNext(m.s), true);	// (Next at the round's end: a new round; the Next key isn't dimmed)
		m.loaded();
		Intent e = m.mk(IntentType::Ended);
		e.load = m.s.load;
		m.go(e);
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.ended.index, played[5]);
		CHECK_EQ(m.s.shuffle, true);	// (the setting stays)
		// Loop all: rounds go on for ever, a new order each, never the last one twice in a row
		Sim a;
		{ Intent sh = a.mk(IntentType::SetShuffle); sh.on = true; sh.rnd = 42; a.go(sh); }
		Intent lp = a.mk(IntentType::SetLoop);
		lp.loop = SESSION_LOOP_ALL;
		a.go(lp);
		CHECK_EQ(a.s.shuffle, true);	// (independent)
		openR(a, 4, 0, 3);
		int ends = 0;
		for (int k = 0; k < 20; k++)
		{
			int was = a.s.index;
			a.loaded();
			Intent x = a.mk(IntentType::Ended);
			x.load = a.s.load;
			x.rnd = 1000 + k;
			a.go(x);
			CHECK_EQ(a.s.index >= 0, true);
			CHECK_EQ(a.s.index != was, true);
			ends++;
		}
		CHECK_EQ(ends, 20);
		CHECK_EQ(checkInvariants(a.s), std::string(""));
		// Next past a round with Loop all: a new round too
		uint64_t load = a.s.load;
		for (int k = 0; k < 6; k++) CHECK_EQ(a.step(1).reject, std::string(""));
		CHECK_EQ(a.s.load > load, true);
		// Loop one with Shuffle: the same song again
		Sim o;
		{ Intent sh = o.mk(IntentType::SetShuffle); sh.on = true; sh.rnd = 42; o.go(sh); }
		Intent one = o.mk(IntentType::SetLoop);
		one.loop = SESSION_LOOP_ONE;
		o.go(one);
		openR(o, 5, 1, 9);
		o.loaded();
		Intent x = o.mk(IntentType::Ended);
		x.load = o.s.load;
		o.go(x);
		CHECK_EQ(o.s.index, 1);
		// another list opened: Shuffle and Loop both kept, a new order from its item
		openR(o, 3, 2, 5);
		CHECK_EQ(o.s.shuffle, true);
		CHECK_EQ(o.s.loop, SESSION_LOOP_ONE);
		CHECK_EQ(o.s.order[0], 2);
		// Shuffle off mid-list: no reload, Next in the queue's order; on again: a new order from the item, no reload
		Sim f;
		{ Intent sh = f.mk(IntentType::SetShuffle); sh.on = true; sh.rnd = 42; f.go(sh); }
		openR(f, 5, 3, 1);
		f.loaded();
		load = f.s.load;
		Intent off = f.mk(IntentType::SetShuffle);
		f.go(off);
		CHECK_EQ(f.s.load, load);
		CHECK_EQ(f.s.order.empty(), true);
		f.step(1);
		CHECK_EQ(f.s.index, 4);
		load = f.s.load;
		Intent on2 = f.mk(IntentType::SetShuffle);
		on2.on = true;
		on2.rnd = 77;
		f.go(on2);
		CHECK_EQ(f.s.load, load);
		CHECK_EQ(f.s.order[0], 4);
		// a file gone: out of the hidden order, its places renumbered
		Intent fg = f.mk(IntentType::FileGone);
		fg.path = "/m/01.mp3";
		f.go(fg);
		CHECK_EQ(f.s.order.size(), (size_t)4);
		CHECK_EQ(checkInvariants(f.s), std::string(""));
	}
	{
		// PlayNext: a file queued right after the item that plays; with Shuffle it plays next in the hidden order too
		Sim m;
		Intent op = m.mk(IntentType::Open);
		op.queue = {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3"};
		op.index = 1;
		op.rnd = 9;
		m.go(op);
		m.loaded();
		uint64_t load = m.s.load;
		Intent pn = m.mk(IntentType::PlayNext);
		pn.path = "/m/z.mp3";
		CHECK_EQ(m.go(pn).reject, std::string(""));
		CHECK_EQ(m.s.queue.size(), (size_t)4);
		CHECK_EQ(m.s.queue[2], std::string("/m/z.mp3"));
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.load, load);	// nothing reloads
		CHECK_EQ(nextPlace(m.s), 2);
		CHECK_EQ(checkInvariants(m.s), std::string(""));
		Intent ph = m.mk(IntentType::PlayNext);
		ph.path = "/m/p.jpg";
		CHECK_EQ(m.go(ph).reject, std::string("photo"));
		Intent sf = m.mk(IntentType::SetShuffle);
		sf.on = true;
		sf.rnd = 7;
		m.go(sf);
		Intent pn2 = m.mk(IntentType::PlayNext);
		pn2.path = "/m/y.mp3";
		CHECK_EQ(m.go(pn2).reject, std::string(""));
		CHECK_EQ(m.s.queue[2], std::string("/m/y.mp3"));
		CHECK_EQ(m.s.order.size(), m.s.queue.size());
		CHECK_EQ(m.s.order[shufflePlace(m.s) + 1], 2);
		CHECK_EQ(checkInvariants(m.s), std::string(""));
		Sim e;
		Intent pe = e.mk(IntentType::PlayNext);
		pe.path = "/m/a.mp3";
		CHECK_EQ(e.go(pe).reject, std::string("nothing"));
	}
	{
		// Keep playing (Extend): a Music rail list at its last song gets the host's drawn songs after it; nothing
		// reloads, those already in the list are left out, they're marked added; refused off the rail, mid-list, with
		// a Loop, from a page. Picking a row of the same list keeps the marks; another list drops them
		Sim m;
		Intent op = m.mk(IntentType::Open);
		op.queue = {"/m/a.mp3", "/m/b.mp3"};
		op.index = 0;
		op.rail = true;
		m.go(op);
		m.loaded();
		CHECK_EQ(m.s.rail, true);
		CHECK_EQ(extendable(m.s), false);
		Intent mid = m.mk(IntentType::Extend);
		mid.queue = {"/m/x.mp3"};
		CHECK_EQ(m.go(mid).reject, std::string("not-last"));
		m.step(1);
		CHECK_EQ(extendable(m.s), true);
		uint64_t load = m.s.load;
		Intent pg = m.mk(IntentType::Extend, "tabA");
		pg.queue = {"/m/x.mp3"};
		CHECK_EQ(m.go(pg).reject, std::string("origin"));
		Intent ex = m.mk(IntentType::Extend);
		ex.queue = {"/m/a.mp3", "/m/x.mp3", "/m/y.mp3", "/m/x.mp3", "/m/p.jpg"};
		CHECK_EQ(m.go(ex).reject, std::string(""));
		CHECK_EQ(m.s.queue.size(), (size_t)4);
		CHECK_EQ(m.s.queue[2], std::string("/m/x.mp3"));
		CHECK_EQ(m.s.queue[3], std::string("/m/y.mp3"));
		CHECK_EQ(m.s.added.size(), (size_t)2);
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.load, load);
		CHECK_EQ(nextPlace(m.s), 2);
		CHECK_EQ(extendable(m.s), false);
		m.step(2);
		Intent none = m.mk(IntentType::Extend);
		none.queue = {"/m/a.mp3"};
		CHECK_EQ(m.go(none).reject, std::string("none"));
		// a row of the same list picked in Up next: the marks stay; Loop on: no more added
		Intent re = m.mk(IntentType::Open);
		re.queue = m.s.queue;
		re.index = 0;
		re.rail = true;
		m.go(re);
		CHECK_EQ(m.s.added.size(), (size_t)2);
		Intent lp = m.mk(IntentType::SetLoop);
		lp.loop = SESSION_LOOP_ALL;
		m.go(lp);
		m.step(3);
		Intent ex2 = m.mk(IntentType::Extend);
		ex2.queue = {"/m/z.mp3"};
		CHECK_EQ(m.go(ex2).reject, std::string("loop"));
		// a playlist (not the rail): never
		Intent pl = m.mk(IntentType::Open);
		pl.queue = {"/m/a.mp3"};
		pl.source = {2, "Mix", "Mix"};
		m.go(pl);
		CHECK_EQ(m.s.added.empty(), true);
		Intent lo = m.mk(IntentType::SetLoop);
		lo.loop = SESSION_LOOP_OFF;
		m.go(lo);
		Intent ex3 = m.mk(IntentType::Extend);
		ex3.queue = {"/m/z.mp3"};
		CHECK_EQ(m.go(ex3).reject, std::string("not-rail"));
		// Stop: the rail and its marks go with the list (I18)
		m.go(m.mk(IntentType::Stop));
		CHECK_EQ(m.s.rail, false);
		CHECK_EQ(checkInvariants(m.s), std::string(""));
		// drawSongs: n of the pool, none excluded, none twice, the same for the same number
		std::vector<std::string> pool{"a", "b", "c", "d", "e", "b"};
		auto d1 = drawSongs(pool, {"a"}, 10, 42), d2 = drawSongs(pool, {"a"}, 10, 42);
		CHECK_EQ(d1.size(), (size_t)4);
		CHECK_EQ(d1 == d2, true);
		CHECK_EQ(std::find(d1.begin(), d1.end(), "a") == d1.end(), true);
		CHECK_EQ(drawSongs(pool, {}, 2, 7).size(), (size_t)2);
	}
	{
		// Recent's rail list played again keeps what Keep playing added (Open's added: only songs of the list, only on
		// the rail); a playlist's Open drops them
		Sim m;
		Intent op = m.mk(IntentType::Open);
		op.queue = {"/m/a.mp3", "/m/b.mp3", "/m/x.mp3", "/m/y.mp3"};
		op.index = 1;
		op.rail = true;
		op.added = {"/m/x.mp3", "/m/y.mp3", "/m/gone.mp3", "/m/x.mp3"};
		m.go(op);
		CHECK_EQ(m.s.added.size(), (size_t)2);
		CHECK_EQ(checkInvariants(m.s), std::string(""));
		Intent pl = m.mk(IntentType::Open);
		pl.queue = op.queue;
		pl.added = op.added;
		pl.source = {2, "Mix", "Mix"};
		m.go(pl);
		CHECK_EQ(m.s.added.empty(), true);
	}
	{
		// Remove from list (Up next): a row out, the item kept; a stale row refused; the playing one removed: the next
		// plays; an added song removed stays out of added; the last one left removed: stopped (I19)
		Sim m;
		Intent op = m.mk(IntentType::Open);
		op.queue = {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3", "/m/x.mp3"};
		op.index = 1;
		op.rail = true;
		op.added = {"/m/x.mp3"};
		m.go(op);
		m.loaded();
		Intent st = m.mk(IntentType::Remove);
		st.index = 0;
		st.path = "/m/b.mp3";
		CHECK_EQ(m.go(st).reject, std::string("stale"));
		Intent r0 = m.mk(IntentType::Remove);
		r0.index = 0;
		r0.path = "/m/a.mp3";
		uint64_t load = m.s.load;
		CHECK_EQ(m.go(r0).reject, std::string(""));
		CHECK_EQ(m.s.queue.size(), (size_t)3);
		CHECK_EQ(m.s.index, 0);
		CHECK_EQ(m.s.queue[0], std::string("/m/b.mp3"));
		CHECK_EQ(m.s.load, load);	// (nothing reloads)
		Intent rx = m.mk(IntentType::Remove);
		rx.index = 2;
		rx.path = "/m/x.mp3";
		CHECK_EQ(m.go(rx).reject, std::string(""));
		CHECK_EQ(m.s.added.empty(), true);
		Intent rn = m.mk(IntentType::Remove);
		rn.index = 0;
		rn.path = "/m/b.mp3";
		CHECK_EQ(m.go(rn).reject, std::string(""));
		CHECK_EQ(m.s.queue.size(), (size_t)1);
		CHECK_EQ(m.s.queue[0], std::string("/m/c.mp3"));
		CHECK_EQ(m.s.index, 0);
		CHECK_EQ(m.s.load != load, true);	// (the next one loads)
		CHECK_EQ(checkInvariants(m.s), std::string(""));
		Intent rl = m.mk(IntentType::Remove);
		rl.index = 0;
		rl.path = "/m/c.mp3";
		CHECK_EQ(m.go(rl).reject, std::string(""));
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.rail, false);
	}
	{
		// Requeue: a song added to the playlist that plays, its last song playing: Next reaches it, nothing reloads
		Sim m;
		Intent op = m.mk(IntentType::Open);
		op.queue = {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3"};
		op.index = 2;
		op.source = {2, "Mix", "/pl/Mix.m3u"};
		m.go(op);
		m.loaded();
		CHECK_EQ(hasNext(m.s), false);
		uint64_t load = m.s.load;
		Intent rq = m.mk(IntentType::Requeue);
		rq.source = op.source;
		rq.queue = {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3", "/m/d.mp3"};
		rq.remap = {0, 1, 2};
		rq.index = 2;
		CHECK_EQ(m.go(rq).reject, std::string(""));
		CHECK_EQ(m.s.load, load);
		CHECK_EQ(hasNext(m.s), true);
		m.step(1);
		CHECK_EQ(m.s.queue[m.s.index], std::string("/m/d.mp3"));
		// another list's edit, or a remap that doesn't fit: refused
		Intent other = m.mk(IntentType::Requeue);
		other.source = {2, "Other", "/pl/Other.m3u"};
		other.queue = rq.queue;
		other.remap = {0, 1, 2, 3};
		other.index = 3;
		CHECK_EQ(m.go(other).reject, std::string("other-list"));
		Intent bad = m.mk(IntentType::Requeue);
		bad.source = op.source;
		bad.queue = {"/m/d.mp3", "/m/a.mp3"};
		bad.remap = {1, -1, -1, 1};
		bad.index = 1;
		CHECK_EQ(m.go(bad).reject, std::string("bad-remap"));
		// Shuffle: what was kept keeps its hidden order, what was added plays after (I13 holds)
		Sim sh;
		{ Intent on = sh.mk(IntentType::SetShuffle); on.on = true; on.rnd = 42; sh.go(on); }
		Intent o2 = sh.mk(IntentType::Open);
		o2.queue = {"/m/a.mp3", "/m/b.mp3", "/m/c.mp3", "/m/d.mp3"};
		o2.index = 1;
		o2.rnd = 5;
		o2.source = op.source;
		sh.go(o2);
		std::vector<int> was = sh.s.order;
		Intent r2 = sh.mk(IntentType::Requeue);
		r2.source = op.source;
		r2.queue = {"/m/b.mp3", "/m/c.mp3", "/m/d.mp3", "/m/e.mp3"};	// a removed, e added
		r2.remap = {-1, 0, 1, 2};
		r2.index = 0;
		CHECK_EQ(sh.go(r2).reject, std::string(""));
		CHECK_EQ(sh.s.order.size(), (size_t)4);
		CHECK_EQ(sh.s.order[0], 0);	// (b, playing, first as before)
		CHECK_EQ(sh.s.order.back(), 3);	// (e, added: last)
		CHECK_EQ(checkInvariants(sh.s), std::string(""));
	}
	{
		// handheld Stop with the browser as output stops the page; the next pick goes to the browser (pref)
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.go(m.mk(IntentType::Stop));
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.s.playing, false);
		m.open(5, 3);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		Intent unserved = m.mk(IntentType::Open);
		unserved.queue = {"/m/x.mkv"};
		unserved.browserCan = false;
		m.go(unserved);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.pref, browserOut("tabA"));
	}
	{
		// browser can't play → skipped in the browser (said in the page), the next one plays there; after a Previous,
		// skipped backwards; a whole list it can't play stops once each was tried
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.report(IntentType::Pos, "tabA", m.s.load, 30, true);
		m.report(IntentType::CantPlay, "tabA", m.s.load);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.s.index, 1);
		CHECK_EQ(m.s.playing, true);
		m.loaded();
		m.step(1);
		m.step(-1);	// back to 1 (under RESTART_S)
		CHECK_EQ(m.s.index, 1);
		m.step(-1);
		CHECK_EQ(m.s.index, 0);
		m.report(IntentType::CantPlay, "tabA", m.s.load);	// at the start going back: nothing before it, it stops
		CHECK_EQ(m.s.index, -1);
		Sim b;
		b.open(5, 3, "tabA");
		b.loaded();
		b.step(-1);
		CHECK_EQ(b.s.index, 2);
		b.report(IntentType::CantPlay, "tabA", b.s.load);
		CHECK_EQ(b.s.index, 1);	// skipped backwards
		CHECK_EQ(b.s.out, browserOut("tabA"));
		Sim all;
		all.open(3, 0, "tabA");
		for (int k = 0; k < 3 && all.s.index >= 0; k++) all.report(IntentType::CantPlay, "tabA", all.s.load);
		CHECK_EQ(all.s.index, -1);	// each tried once, then stopped
		// unanswered load for 8 s → skipped too
		Sim u;
		u.open(5, 0, "tabA");
		u.now += 7900;
		u.host(IntentType::Tick);
		CHECK_EQ(u.s.index, 0);
		u.now += 200;
		u.host(IntentType::Tick);
		CHECK_EQ(u.s.out, browserOut("tabA"));
		CHECK_EQ(u.s.index, 1);
	}
	{
		// a tab that said goodbye as it closed (its beacon): the handheld after 3 s, not 10; a reload back within them
		// keeps the browser; a goodbye after the stream had already gone quiet shortens the wait too (I14 throughout)
		auto bye = [](Sim& m, const std::string& tab) {
			Intent i;
			i.type = IntentType::TabGone;
			i.path = tab;
			i.on = true;
			return m.go(i);
		};
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.report(IntentType::Pos, "tabA", m.s.load, 20, true);
		bye(m, "tabA");
		CHECK_EQ(m.s.goneBye, true);
		m.now += TAB_BYE_GRACE_MS - 1;
		m.host(IntentType::Tick);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		m.now += 2;
		m.host(IntentType::Tick);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(m.s.goneBye, false);
		Sim r;	// a reload: its goodbye, then its stream back within the grace
		r.open(5, 0, "tabA");
		r.loaded();
		bye(r, "tabA");
		r.now += 1500;
		r.host(IntentType::TabBack, "tabA");
		CHECK_EQ(r.s.goneBye, false);
		r.now += TAB_GRACE_MS;
		r.host(IntentType::Tick);
		CHECK_EQ(r.s.out, browserOut("tabA"));
		Sim q;	// counted gone first (quiet), the goodbye after: the shorter grace from when it went
		q.open(5, 0, "tabA");
		q.loaded();
		q.host(IntentType::TabGone, "tabA");
		q.now += 1000;
		bye(q, "tabA");
		q.now += TAB_BYE_GRACE_MS - 1000;
		q.host(IntentType::Tick);
		CHECK_EQ(q.s.out, handheldOut());
	}
	{
		// output tab gone 10 s → handheld paused; tab back within 9 s keeps it
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.report(IntentType::Pos, "tabA", m.s.load, 20, true);
		m.host(IntentType::TabGone, "tabA");
		m.now += 9999;
		m.host(IntentType::Tick);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		m.now += 2;
		m.host(IntentType::Tick);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(m.s.pref, handheldOut());
		CHECK_EQ(m.said("Your browser went \xC2\xB7 paused here"), true);
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 0);
		Sim b;
		b.open(5, 0, "tabA");
		b.loaded();
		b.host(IntentType::TabGone, "tabA");
		b.now += 9000;
		b.host(IntentType::TabBack, "tabA");
		b.now += 5000;
		b.host(IntentType::Tick);
		CHECK_EQ(b.s.out, browserOut("tabA"));
		CHECK_EQ(b.s.playing, true);
	}
	{
		// a second tab takes the output; the first's reports are dropped
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		uint64_t loadA = m.s.load;
		m.output(browserOut("tabB"), "tabB", m.s.v);
		CHECK_EQ(m.report(IntentType::Pos, "tabA", loadA, 70).reject, std::string("stale-report"));
		CHECK_EQ(m.report(IntentType::Pos, "tabA", m.s.load, 70).reject, std::string("stale-report"));
		CHECK_EQ(m.report(IntentType::Loaded, "tabB", m.s.load).reject, std::string(""));
	}
	{
		// Woke after sleep pauses; a new boot resets the page
		Sim m;
		m.open(5, 0);
		m.loaded();
		m.host(IntentType::Slept);
		m.host(IntentType::Woke);
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(takesSnapshot(7, 10, 8, 1), true);
		CHECK_EQ(takesSnapshot(7, 10, 7, 9), false);
		CHECK_EQ(takesSnapshot(7, 10, 7, 10), false);
		CHECK_EQ(takesSnapshot(7, 10, 7, 11), true);
		// a host-only intent from a tab is refused
		Intent t;
		t.type = IntentType::Woke;
		t.origin = "tabA";
		CHECK_EQ(m.go(t).reject, std::string("origin"));
	}
	{
		// FileGone of the current file stops; of an earlier one shifts the index; of a later one keeps it
		Sim m;
		m.open(6, 3);
		Intent g = m.mk(IntentType::FileGone);
		g.path = "/m/01.mp4";
		m.go(g);
		CHECK_EQ(m.s.index, 2);
		CHECK_EQ(m.s.queue[2], std::string("/m/03.mp4"));
		g = m.mk(IntentType::FileGone);
		g.path = "/m/05.mp4";
		m.go(g);
		CHECK_EQ(m.s.index, 2);
		CHECK_EQ(m.s.queue.size(), (size_t)4);
		g = m.mk(IntentType::FileGone);
		g.path = "/m/";
		m.go(g);
		CHECK_EQ(m.s.index, -1);
		CHECK_EQ(m.said("Stopped: the file was deleted"), true);
	}
	{
		// the handheld playing again (hold A) makes it the output
		Sim m;
		m.open(5, 0, "tabA");
		m.loaded();
		m.toggle("tabA");	// the page paused
		m.fx.clear();
		m.output(handheldOut(), "hh", m.s.v);
		m.go(m.mk(IntentType::Play));
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 1);
	}
	{
		// photos never enter the queue; a photo picked alone is refused
		Sim m;
		Intent o = m.mk(IntentType::Open);
		o.queue = {"/m/a.jpg", "/m/b.mp3", "/m/c.png", "/m/d.mp3"};
		o.index = 3;
		m.go(o);
		CHECK_EQ(m.s.queue.size(), (size_t)2);
		CHECK_EQ(m.s.index, 1);
		o = m.mk(IntentType::Open);
		o.queue = {"/m/a.jpg"};
		CHECK_EQ(m.go(o).reject, std::string("empty"));
	}
	{
		// the seen store keeps the last 16 origins: a retry from one pushed out is taken as new
		Sim m;
		m.open(5, 0);
		std::vector<Intent> first;
		for (int k = 0; k < 17; k++)
		{
			Intent i = m.mk(IntentType::Seek, "tab" + std::to_string(k));
			i.t = k;
			first.push_back(i);
			m.go(i);
		}
		CHECK_EQ(m.s.seen.size(), (size_t)16);
		CHECK_EQ(m.go(first[16]).dup, true);
		CHECK_EQ(m.go(first[0]).dup, false);
		CHECK_EQ(m.s.pos, 0.0);
	}
	{
		// Play on (the handheld's picker): a browser refused the sound without a tap waits for one, the wish kept, the
		// place frozen; its play (Pos playing) ends the wait
		Sim m;
		m.open(5, 1);
		m.loaded();
		m.report(IntentType::Pos, "hh", m.s.load, 24, true);
		m.output(browserOut("tabA"), "hh", m.s.v);
		CHECK_EQ(m.s.out, browserOut("tabA"));
		CHECK_EQ(m.s.pref, browserOut("tabA"));
		CHECK_EQ(m.s.pos, 24.0);
		CHECK_EQ(m.report(IntentType::Blocked, "hh", m.s.load).reject, std::string("stale-report"));
		Intent b = m.mk(IntentType::Blocked, "tabA");
		b.load = m.s.load;
		b.hasT = true;
		b.t = 24.2;
		uint64_t v = m.s.v;
		m.go(b);
		CHECK_EQ(m.s.blocked, true);
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.s.loaded, true);
		CHECK_EQ(m.s.v, v + 1);
		m.now += 5000;
		CHECK_EQ(posNow(m.s, m.now), 24.2);	// (nothing sounds: the place doesn't run on)
		m.report(IntentType::Pos, "tabA", m.s.load, 24.2, true);
		CHECK_EQ(m.s.blocked, false);
		CHECK_EQ(m.s.playing, true);
	}
	{
		// waiting for a tap: B on the handheld (SetOutput here) plays here, at the place, its sound reopened
		Sim m;
		m.open(5, 1);
		m.loaded();
		m.output(browserOut("tabA"), "hh", m.s.v);
		Intent b = m.mk(IntentType::Blocked, "tabA");
		b.load = m.s.load;
		m.go(b);
		CHECK_EQ(m.s.blocked, true);
		m.fx.clear();
		m.output(handheldOut(), "hh", m.s.v);
		CHECK_EQ(m.s.blocked, false);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.playing, true);
		CHECK_EQ(m.count(Effect::HhPlay, m.fx), 1);
		CHECK_EQ(m.fx.back().aoReload, true);
		// a pause, a Next, a stop end the wait; a paused session has nothing to wait for
		Sim p;
		p.open(5, 1, "tabA");
		p.loaded();
		Intent k = p.mk(IntentType::Blocked, "tabA");
		k.load = p.s.load;
		p.go(k);
		p.toggle();
		CHECK_EQ(p.s.blocked, false);
		k = p.mk(IntentType::Blocked, "tabA");
		k.load = p.s.load;
		CHECK_EQ(p.go(k).reject, std::string("paused"));
		p.toggle();
		k = p.mk(IntentType::Blocked, "tabA");
		k.load = p.s.load;
		p.go(k);
		CHECK_EQ(p.s.blocked, true);
		uint64_t oldLoad = p.s.load;
		p.step(1);
		CHECK_EQ(p.s.blocked, false);
		CHECK_EQ(p.s.out, browserOut("tabA"));
		// (the old load's word comes late: dropped)
		k = p.mk(IntentType::Blocked, "tabA");
		k.load = oldLoad;
		CHECK_EQ(p.go(k).reject, std::string("stale-report"));
	}
	{
		// the waiting tab gone 10 s: the handheld, paused (never sound by itself), the wait over
		Sim m;
		m.open(3, 0, "tabA");
		m.loaded();
		Intent b = m.mk(IntentType::Blocked, "tabA");
		b.load = m.s.load;
		m.go(b);
		m.host(IntentType::TabGone, "tabA");
		m.now += TAB_GRACE_MS;
		m.host(IntentType::Tick);
		CHECK_EQ(m.s.out, handheldOut());
		CHECK_EQ(m.s.playing, false);
		CHECK_EQ(m.s.blocked, false);
	}
}

// the property test: a model network (delay, reordering, 10 % duplicates, 5 % drops retried with the same seq), model
// renderers for the output, random intents of every kind; I1–I10 after every apply, liveness once it all settles
static int fuzzEnded = 0;	// sessions the fuzz left with a finished list (it must get there to test it)
static int fuzzShuffled = 0, fuzzUnshuffled = 0, fuzzRounds = 0;	// Shuffle turned on / off while playing; new rounds
static int fuzzPlayNext = 0;	// Play next taken while an item played
static int fuzzRequeued = 0;	// playlist edits taken while an item played (shuffled or not)
static int fuzzExtended = 0;	// Keep playing's songs added at a Music rail list's end
static int fuzzRemoved = 0, fuzzRemovedNow = 0;	// Up next's rows removed; of them, the one that played
static bool fuzzSession(uint32_t seed, int steps)
{
	std::mt19937 rng(seed);
	std::mt19937_64 rr(seed * 7919 + 1);	// (Shuffle's random numbers: a stream of their own)
	auto pick = [&](int n) { return (int)(rng() % (uint32_t)n); };
	Session s;
	s.boot = seed + 1;
	int64_t now = 1000;
	struct Msg { Intent i; int64_t at; };
	std::vector<Msg> net;
	std::map<std::string, uint64_t> seqs;
	std::map<std::string, Session> view;	// each tab's last snapshot
	const char* TABS[] = {"tabA", "tabB"};
	const char* FILES[] = {"/m/01.mp3", "/m/02.mp3", "/m/03.mkv", "/m/04.mp4", "/m/05.mp3", "/m/06.jpg", "/m/07.mp3"};
	std::string why;
	int at = 0;
	auto run = [&](const Intent& i) {
		Result r = apply(s, i, now);
		std::string bad = checkTransition(s, i, r, now);
		if (bad.empty() && i.seq > 0)
		{
			// the same message again at once: the same answer, nothing done twice (I10)
			Result again = apply(r.s, i, now);
			if (!again.dup || again.reject != r.reject || !again.fx.empty() || again.s.v != r.s.v) bad = "I10: a repeat wasn't a dup";
		}
		if (!bad.empty() && why.empty()) why = bad + " (" + intentName(i.type) + " from " + i.origin + ", step " + std::to_string(at) + ")";
		if (s.ended.index < 0 && r.s.ended.index >= 0) fuzzEnded++;
		if (i.type == IntentType::Requeue && r.reject.empty() && !r.dup) fuzzRequeued++;
		if (i.type == IntentType::PlayNext && r.reject.empty() && !r.dup) fuzzPlayNext++;
		if (i.type == IntentType::Extend && r.reject.empty() && !r.dup) fuzzExtended++;
		if (i.type == IntentType::Remove && r.reject.empty() && !r.dup) { fuzzRemoved++; if (i.index == s.index) fuzzRemovedNow++; }
		if (i.type == IntentType::SetShuffle && r.reject.empty() && !r.dup && s.index >= 0)
			(r.s.shuffle ? fuzzShuffled : fuzzUnshuffled) += s.shuffle != r.s.shuffle;
		// a shuffled round that went on past its end (Loop all: a new round)
		if (i.type == IntentType::Ended && r.reject.empty() && !r.dup && s.shuffle && s.index >= 0 && r.s.index >= 0 &&
			shufflePlace(s) + 1 == (int)s.order.size() && s.order.size() > 1)
			fuzzRounds++;
		s = r.s;
	};
	auto userIntent = [&](const std::string& origin) {
		Intent i;
		i.origin = origin;
		i.seq = ++seqs[origin];
		i.basis = origin == "hh" ? s.v : view[origin].v;
		static const IntentType KINDS[] = {IntentType::Open, IntentType::Play, IntentType::Pause, IntentType::Seek,
			IntentType::SeekBy, IntentType::Step, IntentType::Step, IntentType::Step, IntentType::SetAudio, IntentType::SetSub,
			IntentType::SetSpeed, IntentType::SetLoop, IntentType::SetOutput, IntentType::SetOutput, IntentType::Stop,
			IntentType::PhotoPark, IntentType::PhotoResume, IntentType::FileGone, IntentType::SetShuffle, IntentType::Requeue, IntentType::PlayNext, IntentType::Extend, IntentType::Remove};
		i.type = KINDS[pick((int)(sizeof KINDS / sizeof KINDS[0]))];
		switch (i.type)
		{
		case IntentType::Open:
		{
			int n = 1 + pick(6);
			for (int k = 0; k < n; k++) i.queue.push_back(FILES[pick(7)]);
			i.index = pick(n + 1) - (pick(10) == 0 ? 1 : 0);
			i.t = pick(4) ? 0 : pick(200);
			i.browserCan = pick(5) != 0;
			i.rnd = rr();
			i.rail = pick(2) == 0;
			if (pick(3) == 0) i.added = {FILES[pick(7)], "/m/r" + std::to_string(pick(20)) + ".mp3"};
			if (pick(2))
			{
				i.hasOut = true;
				int o = pick(3);
				i.out = o == 0 ? handheldOut() : browserOut(TABS[o - 1]);
			}
			break;
		}
		case IntentType::Seek: i.t = pick(400) - 50; break;
		case IntentType::SeekBy: i.t = pick(60) - 30; break;
		case IntentType::Step: i.n = pick(9) - 4; i.browserCan = pick(5) != 0; i.rnd = rr(); break;
		case IntentType::SetAudio: case IntentType::SetSub:
			i.audio = i.sub = {pick(4) - 1, pick(4), "eng", "Track " + std::to_string(pick(3)), false, true};
			break;
		case IntentType::SetSpeed: i.speed = 0.25 * pick(12); break;
		case IntentType::SetLoop: i.loop = pick(4) - (pick(8) == 0 ? 1 : 0); break;
		case IntentType::SetOutput:
		{
			i.hasOut = pick(20) != 0;
			int o = pick(3);
			i.out = o == 0 ? handheldOut() : browserOut(TABS[o - 1]);
			if (pick(2)) { i.hasT = true; i.t = pick(300); }
			break;
		}
		case IntentType::PhotoPark: if (pick(2)) { i.hasT = true; i.t = pick(300); } break;
		case IntentType::SetShuffle: i.on = pick(3) == 0; i.rnd = rr(); break;
		case IntentType::FileGone: i.path = pick(6) ? FILES[pick(7)] : "/m"; break;
		case IntentType::PlayNext:
			// (a growing list makes a round's end rarer, so most of these turn into a Step)
			if (pick(4)) { i.type = IntentType::Step; i.n = 1; i.browserCan = true; i.rnd = rr(); break; }
			i.path = pick(8) ? FILES[pick(7)] : "/m/x.jpg";
			break;
		case IntentType::Remove:
			// Up next's Remove from list: a row as shown (now and then one that moved: stale)
			i.index = s.queue.empty() ? 0 : pick((int)s.queue.size() + 1) - (pick(10) == 0 ? 1 : 0);
			i.path = i.index >= 0 && i.index < (int)s.queue.size() && pick(10) ? s.queue[i.index] : FILES[pick(7)];
			break;
		case IntentType::Extend:
			// (the host's: Keep playing at a Music rail list's end)
			for (int k = 1 + pick(3); k > 0; k--) i.queue.push_back(pick(8) ? "/m/r" + std::to_string(pick(20)) + ".mp3" : FILES[pick(7)]);
			break;
		case IntentType::Requeue:
		{
			// the list as a playlist edit leaves it: some gone (never the one playing), some added at the end
			i.source = pick(8) ? s.source : SessionSource{2, "x", "/pl/x.m3u"};
			if (s.index < 0) break;
			for (int k = 0; k < (int)s.queue.size(); k++)
			{
				if (k != s.index && pick(4) == 0) { i.remap.push_back(-1); continue; }
				if (k == s.index) i.index = (int)i.queue.size();
				i.remap.push_back((int)i.queue.size());
				i.queue.push_back(s.queue[k]);
			}
			for (int k = pick(3); k > 0; k--) i.queue.push_back(FILES[pick(7)]);
			if (pick(10) == 0 && !i.remap.empty()) i.remap[0] = (int)i.queue.size();	// (a bad one, now and then)
			break;
		}
		default: break;
		}
		return i;
	};
	// a renderer's report, from what it last saw (a tab's view lags; the handheld's is the session)
	auto rendererReport = [&](const std::string& origin) -> bool {
		const Session& v = origin == "hh" ? s : view[origin];
		if (v.index < 0 || outOrigin(v) != origin) return false;
		Intent i;
		i.origin = origin;
		i.seq = ++seqs[origin];
		i.basis = v.v;
		i.load = v.load;
		int r = pick(22);
		i.type = r < 6 ? IntentType::Loaded : r < 16 ? IntentType::Pos : r < 18 ? IntentType::Ended : r < 20 ? IntentType::CantPlay
			: IntentType::Blocked;
		i.hasT = pick(2);
		i.dur = 30 + pick(300);
		i.audioOnly = pick(2);
		i.t = pick(330);
		i.playing = pick(4) ? v.playing : !v.playing;
		static const char* REASONS[] = {"format", "net", "error", "timeout"};
		i.reason = REASONS[pick(4)];
		i.rnd = rr();
		if (origin == "hh") run(i);
		else net.push_back({i, now + pick(2000)});
		return true;
	};
	auto send = [&](const Intent& i) {
		int r = pick(100);
		if (r < 5) net.push_back({i, now + 3000 + pick(3000)});	// dropped, retried with the same seq later
		else
		{
			net.push_back({i, now + pick(800)});
			if (r < 15) net.push_back({i, now + pick(1500)});	// duplicated
		}
	};
	auto deliver = [&](size_t k) {
		Intent i = net[k].i;
		net.erase(net.begin() + k);
		run(i);
	};
	for (at = 0; at < steps && why.empty(); at++)
	{
		now += pick(300);
		int r = pick(100);
		if (r < 25) run(userIntent("hh"));
		else if (r < 50) send(userIntent(TABS[pick(2)]));
		else if (r < 68)
		{
			const char* ORIGINS[] = {"hh", "tabA", "tabB"};
			rendererReport(ORIGINS[pick(3)]);
		}
		else if (r < 80) { if (!net.empty()) deliver(pick((int)net.size())); }
		else if (r < 88)
		{
			now += pick(15001);
			Intent t;
			run(t);
		}
		else if (r < 93)
		{
			Intent t;
			t.type = pick(2) ? IntentType::TabGone : IntentType::TabBack;
			t.path = TABS[pick(2)];
			run(t);
		}
		else if (r < 95)
		{
			Intent t;
			t.type = pick(2) ? IntentType::Slept : IntentType::Woke;
			run(t);
		}
		else view[TABS[pick(2)]] = s;
		// what's due arrives (in its own order)
		for (size_t k = 0; k < net.size() && why.empty();)
			if (net[k].at <= now && pick(3)) deliver(k);
			else k++;
	}
	// settle: everything delivered, the renderers up to date, time passing: something plays, or it stopped, or it says
	// why it can't
	while (!net.empty() && why.empty()) deliver(pick((int)net.size()));
	for (int round = 0; round < 4 && why.empty(); round++)
	{
		now += 30000;
		run(Intent());
		if (s.index >= 0 && !s.loaded && s.error.empty() && !s.parked)
		{
			Intent i;
			i.type = IntentType::Loaded;
			i.origin = outOrigin(s);
			i.seq = ++seqs[i.origin];
			i.basis = s.v;
			i.load = s.load;
			i.dur = 120;
			run(i);
		}
	}
	if (why.empty() && !(s.index == -1 || s.loaded || !s.error.empty() || s.parked)) why = "I6: stuck after settling";
	if (!why.empty())
	{
		fprintf(stderr, "fuzzSession seed %u: %s\n", seed, why.c_str());
		return false;
	}
	return true;
}

// matchTrack against tests/session_vectors.txt, which web/js/match.js runs too (tools/web-smoke.sh)
static void testMatchVectors()
{
	std::ifstream f(BP_TESTS_DIR "/session_vectors.txt");
	std::string line;
	int n = 0;
	auto split = [](const std::string& s, const std::string& sep) {
		std::vector<std::string> out;
		size_t at = 0;
		for (size_t k; (k = s.find(sep, at)) != std::string::npos; at = k + sep.size()) out.push_back(s.substr(at, k - at));
		out.push_back(s.substr(at));
		return out;
	};
	while (std::getline(f, line))
	{
		if (line.empty() || line[0] == '#') continue;
		auto c = split(line, "\t");
		if (c.size() != 8) { CHECK_EQ(line, std::string("8 columns")); continue; }
		TrackPick k;
		k.set = c[1] == "1";
		k.ord = atoi(c[2].c_str());
		k.of = atoi(c[3].c_str());
		k.lang = c[4];
		k.label = c[5];
		k.external = c[6] == "1";
		std::vector<TrackInfo> list;
		for (auto& t : split(c[7], " ;; "))
		{
			auto x = split(t, "|");
			if (x.size() == 4) list.push_back({x[0], x[1], x[2] == "1", x[3] == "1"});
		}
		CHECK_EQ(matchTrack(k, list), atoi(c[0].c_str()));
		n++;
	}
	CHECK_EQ(n >= 10, true);
}

static void testSessionFuzz()
{
	int runs = 2000;
	if (const char* n = getenv("BP_FUZZ")) runs = std::max(1, atoi(n));
	int bad = 0;
	for (int k = 0; k < runs && bad < 5; k++)
		if (!fuzzSession(1000 + k, 200)) bad++;
	failures += bad;
	// (Shuffle, a lasting mode, makes a list's end rarer: every item once first)
	CHECK_EQ(fuzzEnded > runs / 40, true);
	CHECK_EQ(fuzzShuffled > runs / 20 && fuzzUnshuffled > runs / 40, true);
	CHECK_EQ(fuzzRounds > 0, true);
	CHECK_EQ(fuzzRequeued > 0, true);
	CHECK_EQ(fuzzPlayNext > 0, true);
	CHECK_EQ(fuzzExtended > 0, true);
	CHECK_EQ(fuzzRemoved > 0 && fuzzRemovedNow > 0, true);
}

// picture subtitles for the browser: the cue timing rules, the window a request may ask for, the paletted PNG
static void testPicSubs()
{
	auto ev = [](double s, double e, bool clear, int id) { PicEvent x; x.start = s; x.end = e; x.clear = clear; x.id = id; return x; };
	// PGS: no end times; an empty event ends the one before, the next picture replaces it
	{
		auto c = pictureCues({ev(10, -1, false, 0), ev(13, -1, true, 1), ev(20, -1, false, 2), ev(22, -1, false, 3), ev(25, -1, true, 4)}, 0, 60, 40, false);
		CHECK_EQ(c.size(), (size_t)3);
		CHECK_EQ(c[0].start, 10.0); CHECK_EQ(c[0].end, 13.0); CHECK_EQ(c[0].id, 0);
		CHECK_EQ(c[1].end, 22.0); CHECK_EQ(c[2].end, 25.0); CHECK_EQ(c[2].id, 3);
	}
	// VobSub: its own stop time, cut short by a picture that comes sooner; read out of order, sorted
	{
		auto c = pictureCues({ev(5, 8, false, 1), ev(1, 4, false, 0), ev(7, 9, false, 2)}, 0, 60, 40, false);
		CHECK_EQ(c.size(), (size_t)3);
		CHECK_EQ(c[0].id, 0); CHECK_EQ(c[0].end, 4.0); CHECK_EQ(c[1].end, 7.0); CHECK_EQ(c[2].end, 9.0);
	}
	// no end and nothing after: on to where reading stopped (a later window says more), 5 s at the end of the file
	{
		auto c = pictureCues({ev(50, -1, false, 0)}, 0, 60, 70, false);
		CHECK_EQ(c.size(), (size_t)1); CHECK_EQ(c[0].end, 70.0);
		c = pictureCues({ev(50, -1, false, 0)}, 0, 60, 50, true);
		CHECK_EQ(c[0].end, 55.0);
		// never over maxShow (a VobSub stop of 4294967 s, as ffmpeg's conversions write)
		c = pictureCues({ev(50, 50 + 4294967.295, false, 0)}, 0, 60, 70, false);
		CHECK_EQ(c[0].end, 110.0);
	}
	// the window: a cue showing as it starts is in, one before it or from its end on is out; same time: the last wins
	{
		auto c = pictureCues({ev(5, 12, false, 0), ev(2, 4, false, 1), ev(60, 62, false, 2), ev(30, 31, false, 3), ev(30, 33, false, 4)}, 10, 60, 70, false);
		CHECK_EQ(c.size(), (size_t)2);
		CHECK_EQ(c[0].id, 0); CHECK_EQ(c[1].id, 4);
	}
	double f = 0, t = 0;
	CHECK_EQ(pictureWindow(30, 90, 120, f, t), true); CHECK_EQ(f, 30.0); CHECK_EQ(t, 90.0);
	CHECK_EQ(pictureWindow(-5, 500, 120, f, t), true); CHECK_EQ(f, 0.0); CHECK_EQ(t, 120.0);
	CHECK_EQ(pictureWindow(90, 30, 120, f, t), false);
	CHECK_EQ(pictureWindow(NAN, 30, 120, f, t), false);
	CHECK_EQ(pictureWindow(2e6, 2e6 + 1, 120, f, t), false);

	// the PNG: signature, chunks with good CRCs, a palette with alpha, and the rows back out of IDAT
	{
		const int W = 5, H = 3, STRIDE = 8;
		uint8_t idx[STRIDE * H];
		for (int i = 0; i < STRIDE * H; i++) idx[i] = (uint8_t)(i % 3);
		uint32_t pal[3] = {0x00000000u, 0xffffffffu, 0x80102030u};
		std::string png = pngIndexed(W, H, idx, STRIDE, pal, 3);
		CHECK_EQ(png.compare(0, 8, std::string("\x89PNG\r\n\x1a\n", 8)), 0);
		auto be = [&](size_t o) { return (uint32_t)(uint8_t)png[o] << 24 | (uint32_t)(uint8_t)png[o + 1] << 16 | (uint32_t)(uint8_t)png[o + 2] << 8 | (uint8_t)png[o + 3]; };
		std::map<std::string, std::string> chunks;
		std::vector<std::string> order;
		size_t o = 8;
		bool crcOk = true;
		while (o + 12 <= png.size())
		{
			uint32_t n = be(o);
			std::string type = png.substr(o + 4, 4);
			if (crc32(0, (const Bytef*)png.data() + o + 4, n + 4) != be(o + 8 + n)) crcOk = false;
			chunks[type] = png.substr(o + 8, n);
			order.push_back(type);
			o += 12 + n;
		}
		CHECK_EQ(crcOk, true);
		CHECK_EQ(o, png.size());
		CHECK_EQ(order.size(), (size_t)5);
		CHECK_EQ(order.front(), std::string("IHDR")); CHECK_EQ(order.back(), std::string("IEND"));
		CHECK_EQ(chunks["IHDR"].size(), (size_t)13);
		CHECK_EQ((int)(uint8_t)chunks["IHDR"][9], 3);	// paletted
		CHECK_EQ(chunks["PLTE"], std::string("\x00\x00\x00\xff\xff\xff\x10\x20\x30", 9));
		CHECK_EQ(chunks["tRNS"], std::string("\x00\xff\x80", 3));
		std::string raw((W + 1) * H, '\0');
		uLongf n = raw.size();
		CHECK_EQ(uncompress((Bytef*)&raw[0], &n, (const Bytef*)chunks["IDAT"].data(), chunks["IDAT"].size()), Z_OK);
		CHECK_EQ((size_t)n, raw.size());
		bool rows = true;
		for (int y = 0; y < H; y++)
		{
			if (raw[y * (W + 1)] != 0) rows = false;
			for (int x = 0; x < W; x++)
				if ((uint8_t)raw[y * (W + 1) + 1 + x] != idx[y * STRIDE + x]) rows = false;
		}
		CHECK_EQ(rows, true);
		CHECK_EQ(pngIndexed(0, 3, idx, STRIDE, pal, 3), std::string());
		CHECK_EQ(pngIndexed(W, H, idx, 2, pal, 3), std::string());
	}
}

// the Suwayomi GraphQL client: every request body is built and every recorded answer (from tests/fixtures/suwayomi/)
// is parsed, with the same small JSON reader the rest of bpcore uses.
static void testSuwayomi()
{
	// a saved series checked against the engine's own database: title, source and chapter ids
	{
		SuwayomiMangaCheck chk;
		std::string err;
		CHECK_EQ(suwayomiCheckManga(7).find("manga(id: $id)") != std::string::npos, true);
		CHECK_EQ(suwayomiParseCheckManga(R"({"data":{"manga":{"id":7,"title":"Genius","sourceId":"4688509366795716377",)"
			R"("chapters":{"nodes":[{"id":11},{"id":12}]}}}})", chk, err), true);
		CHECK_EQ(chk.title, std::string("Genius"));
		CHECK_EQ(chk.sourceId, std::string("4688509366795716377"));
		CHECK_EQ(chk.chapterIds.size(), (size_t)2);
		CHECK_EQ(chk.chapterIds[1], 12);
		// an id the engine doesn't know: its errors, so no manga
		CHECK_EQ(suwayomiParseCheckManga(R"({"data":null,"errors":[{"message":"Collection is empty."}]})", chk, err), false);
	}
	const std::string F = std::string(BP_TESTS_DIR) + "/fixtures/suwayomi/";
	// a fixture is read into a string; the file is always there (a missing one is a test failure, not a skip)
	auto read = [](const std::string& path) -> std::string
	{
		std::ifstream f(path);
		return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	};

	// ---- request bodies: each is a JSON string the caller POSTs to /api/graphql ----

	// addExtensionStore: the index url is a variable; the query names the mutation, and the variable is
	// escaped (a url with quotes or backslashes would otherwise break the body)
	std::string add = suwayomiAddExtensionStore("https://github.com/keiyoushi/extensions/raw/repo/index.pb");
	CHECK_EQ(add.find("\"addExtensionStore\"") != std::string::npos || add.find("addExtensionStore") != std::string::npos, true);
	CHECK_EQ(add.find("keiyoushi") != std::string::npos, true);
	std::string remove = suwayomiRemoveExtensionStore("https://github.com/keiyoushi/extensions/raw/repo/index.pb");
	CHECK_EQ(remove.find("removeExtensionStore") != std::string::npos, true);
	// install / update / uninstall: the same mutation name, different isInstalled flags in the body
	std::string inst = suwayomiInstallExtension("eu.kanade.tachiyomi.extension.all.mangaplus");
	CHECK_EQ(inst.find("eu.kanade.tachiyomi.extension.all.mangaplus") != std::string::npos, true);
	CHECK_EQ(inst.find("isInstalled") != std::string::npos, true);
	std::string upd = suwayomiUpdateExtension("eu.kanade.tachiyomi.extension.all.mangaplus");
	CHECK_EQ(upd.find("updateExtension") != std::string::npos, true);
	std::string unin = suwayomiUninstallExtension("eu.kanade.tachiyomi.extension.all.mangaplus");
	CHECK_EQ(unin.find("isInstalled") != std::string::npos, true);
	// the catalogue queries: popular / latest / search, with the source id and page sent as variables
	std::string pop = suwayomiFetchSourceMangaPopular("1998944621602463790", 1);
	CHECK_EQ(pop.find("POPULAR") != std::string::npos, true);
	CHECK_EQ(pop.find("1998944621602463790") != std::string::npos, true);
	std::string lat = suwayomiFetchSourceMangaLatest("1998944621602463790", 1);
	CHECK_EQ(lat.find("type: LATEST") != std::string::npos, true);
	// what Suwayomi v2.4's schema requires, checked against a live server: these are mutations, an extension is
	// changed by id + patch, a chapter's pages by chapterId, the enum is LATEST, the filters a union (name per type)
	CHECK_EQ(suwayomiFetchExtensions().find("mutation { fetchExtensions(input: {})") != std::string::npos, true);
	CHECK_EQ(inst.find("patch: {install: true}") != std::string::npos, true);
	CHECK_EQ(upd.find("patch: {update: true}") != std::string::npos, true);
	CHECK_EQ(unin.find("patch: {uninstall: true}") != std::string::npos, true);
	CHECK_EQ(pop.rfind("{\"query\":\"mutation", 0) == 0, true);
	CHECK_EQ(lat.find("LATEST_UPDATES") == std::string::npos, true);
	CHECK_EQ(suwayomiFetchChapterPages(6).find("chapterId: $id") != std::string::npos, true);
	CHECK_EQ(suwayomiFetchMangaAndChapters(1).find("fetchManga: true, fetchChapters: true") != std::string::npos, true);
	CHECK_EQ(suwayomiFetchSourceFilters("1").find("filters { __typename name") == std::string::npos, true);
	// a search body carries the query text, escaped; a "&" in the query is not the JSON separator
	std::string srch = suwayomiFetchSourceMangaSearch("1998944621602463790", "one & piece", 1, "[]");
	CHECK_EQ(srch.find("SEARCH") != std::string::npos, true);
	CHECK_EQ(srch.find("one ") != std::string::npos, true);
	// the source id in the request is a string, never a number (the 64-bit overflow rule)
	CHECK_EQ(pop.find("\"1998944621602463790\"") != std::string::npos, true);

	// ---- parsers: each fixture is a real Suwayomi v2.4.2366 answer ----

	std::string error;

	// the GraphQL error check: a body with errors is caught; a good body is not flagged
	CHECK_EQ(suwayomiCheckErrors("{\"errors\":[{\"message\":\"not found\"}]}", error), true);
	CHECK_EQ(error, std::string("not found"));
	CHECK_EQ(suwayomiCheckErrors("{\"data\":{\"hello\":\"world\"}}", error), false);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(suwayomiCheckErrors("not json", error), false);

	// add-store.json: the store was created; the parser sees a data.addExtensionStore path and nothing else
	std::string addStore = read(F + "add-store.json");
	CHECK_EQ(suwayomiParseAddExtensionStore(addStore, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(suwayomiParseAddExtensionStore("{}", error), false);
	CHECK_EQ(suwayomiParseAddExtensionStore("{\"errors\":[{\"message\":\"store exists\"}]}", error), false);
	CHECK_EQ(error, std::string("store exists"));

	// extensions.json: the full extension list
	std::string extsJson = read(F + "extensions.json");
	std::vector<SuwayomiExt> exts;
	CHECK_EQ(suwayomiParseExtensions(extsJson, exts, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(exts.empty(), false);
	// the MANGA Plus extension is in the list (the fixture has it)
	bool foundMp = false;
	for (const SuwayomiExt& e : exts)
		if (e.pkgName == "eu.kanade.tachiyomi.extension.all.mangaplus")
		{
			foundMp = true;
			CHECK_EQ(e.name, std::string("MANGA Plus by SHUEISHA"));
			CHECK_EQ(e.lang, std::string("all"));
			CHECK_EQ(e.versionName, std::string("1.6.68"));
			CHECK_EQ(e.versionCode, (int64_t)106068);
			CHECK_EQ(e.isNsfw, false);
			CHECK_EQ(e.isInstalled, false);
			CHECK_EQ(e.iconUrl, std::string("/api/v1/extension/icon/eu.kanade.tachiyomi.extension.all.mangaplus"));
		}
	CHECK_EQ(foundMp, true);
	{
		// an installed extension that no repository lists any more: parsed, marked, listed last, never offered if not installed
		std::vector<SuwayomiExt> ob;
		CHECK_EQ(suwayomiParseExtensions(read(F + "extensions-obsolete.json"), ob, error), true);
		CHECK_EQ(ob.size(), (size_t)4);
		CHECK_EQ(ob[0].isObsolete && suwayomiInstalledObsolete(ob[0]), true);
		CHECK_EQ(suwayomiInstalledObsolete(ob[1]) || suwayomiInstalledObsolete(ob[3]), false);
		CHECK_EQ(ob[2].isObsolete && !suwayomiInstalledObsolete(ob[2]), true);	// obsolete, not installed
		CHECK_EQ(suwayomiExtListed(ob[0], false, true), true);	// the installed one stays listed
		CHECK_EQ(suwayomiExtListed(ob[2], true, true), false);	// the uninstalled obsolete one is hidden
		CHECK_EQ(suwayomiExtListed(ob[3], true, true), true);
		CHECK_EQ(suwayomiAvailableRank(ob[0]), 3);
		CHECK_EQ(suwayomiAvailableRank(ob[1]), 1);
		CHECK_EQ(suwayomiAvailableRank(ob[3]), 2);
		// Installed's order: Alpha (obsolete) sorts after Beta though its name is first
		CHECK_EQ(suwayomiInstalledBefore(ob[1], ob[0]), true);
		CHECK_EQ(suwayomiInstalledBefore(ob[0], ob[1]), false);
	}
	// a malformed answer isn't usable
	CHECK_EQ(suwayomiParseExtensions("not json", exts, error), false);
	// the list carries each extension's sources: an installed one's are taken from it (a lost sources.tsv heals),
	// and one installed with none is an extension the engine couldn't load
	CHECK_EQ(suwayomiFetchExtensions().find("source { nodes { id name lang displayName supportsLatest isNsfw } }") != std::string::npos, true);
	{
		std::string j = "{\"data\":{\"fetchExtensions\":{\"extensions\":["
			"{\"pkgName\":\"a.komiku\",\"name\":\"Komiku\",\"isInstalled\":true,\"source\":{\"nodes\":[{\"id\":\"4838485846640015979\",\"name\":\"Komiku\",\"lang\":\"id\",\"displayName\":\"Komiku (ID)\",\"supportsLatest\":true,\"isNsfw\":false}]}},"
			"{\"pkgName\":\"a.broken\",\"name\":\"Broken\",\"isInstalled\":true,\"source\":{\"nodes\":[]}},"
			"{\"pkgName\":\"a.old\",\"name\":\"Old\",\"isInstalled\":false}]}}}";
		std::vector<SuwayomiExt> ex;
		CHECK_EQ(suwayomiParseExtensions(j, ex, error), true);
		CHECK_EQ(ex.size(), (size_t)3);
		CHECK_EQ(ex[0].sourcesKnown, true);
		CHECK_EQ(ex[0].sources.size(), (size_t)1);
		CHECK_EQ(ex[0].sources[0].id, std::string("4838485846640015979"));
		CHECK_EQ(ex[0].sources[0].displayName, std::string("Komiku (ID)"));
		CHECK_EQ(ex[1].sourcesKnown && ex[1].sources.empty(), true);
		CHECK_EQ(ex[2].sourcesKnown, false);
	}

	// install.json: the sources an install returns; ids are strings (the 64-bit overflow rule)
	std::string instJson = read(F + "install.json");
	std::vector<SuwayomiSource> sources;
	CHECK_EQ(suwayomiParseInstallResult(instJson, sources, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(sources.size(), (size_t)9);
	// the first source (MANGA Plus EN) carries the id as a string; the int 1998944621602463790 overflows a double,
	// so it must come out as the exact text the server wrote
	CHECK_EQ(sources[0].id, std::string("1998944621602463790"));
	CHECK_EQ(sources[0].name, std::string("MANGA Plus by SHUEISHA"));
	CHECK_EQ(sources[0].lang, std::string("en"));
	CHECK_EQ(sources[0].displayName, std::string("MANGA Plus by SHUEISHA (EN)"));
	CHECK_EQ(sources[0].supportsLatest, true);
	CHECK_EQ(sources[0].isNsfw, false);
	// the last one (DE): different id, same name, different lang
	CHECK_EQ(sources[8].lang, std::string("de"));
	CHECK_EQ(sources[8].id, std::string("1893513843840146580"));

	// filters-mangaplus.json: the source's filter definitions, onto the MangaFilter structs the sheet uses
	std::string filtJson = read(F + "filters-mangaplus.json");
	std::vector<MangaFilter> defs;
	CHECK_EQ(suwayomiParseFilters(filtJson, defs, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(defs.size(), (size_t)2);	// Status and Genre, both SelectFilter
	CHECK_EQ(defs[0].type, std::string("select"));
	CHECK_EQ(defs[0].name, std::string("Status"));
	CHECK_EQ(defs[0].options.size(), (size_t)3);	// Serializing, Completed, One-shot
	CHECK_EQ(defs[0].options[0].name, std::string("Serializing"));
	CHECK_EQ(defs[0].options[1].name, std::string("Completed"));
	// the default is index 0, which maps to the first option's id
	CHECK_EQ(defs[0].textDefault, std::string("Serializing"));
	CHECK_EQ(defs[1].name, std::string("Genre"));
	CHECK_EQ(defs[1].options.size(), (size_t)16);
	CHECK_EQ(defs[1].options[1].name, std::string("Battle / Action"));

	// the reverse: the sheet's chosen values onto the Suwayomi filter input list
	std::vector<MangaFilterValue> vals = mangaFilterDefaults(defs);
	vals[0].select = "Completed";	// index 1
	vals[1].select = "Romance";	// index 5 (All=0, Battle/Action=1, Comedy=2, Sport=3, Mystery=4, Romance=5)
	std::string inputs = suwayomiFilterInputsJson(defs, vals);
	// the input is a JSON array; each entry has a position and the right state field for its type
	CHECK_EQ(inputs.find("\"position\":0") != std::string::npos, true);
	CHECK_EQ(inputs.find("\"selectState\":1") != std::string::npos, true);	// Status = Completed = index 1
	CHECK_EQ(inputs.find("\"position\":1") != std::string::npos, true);
	CHECK_EQ(inputs.find("\"selectState\":5") != std::string::npos, true);	// Genre = Romance = index 5 (All Battle Comedy Sport Mystery Romance)

	// popular.json: one page of a source's popular catalogue
	std::string popJson = read(F + "popular.json");
	std::vector<SuwayomiManga> mangas;
	bool hasMore = true;
	CHECK_EQ(suwayomiParseSourceManga("http://127.0.0.1:4567", popJson, mangas, hasMore, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(mangas.empty(), false);
	CHECK_EQ(hasMore, false);	// the fixture says hasNextPage:false
	CHECK_EQ(mangas[0].id, 1);
	CHECK_EQ(mangas[0].title, std::string("One Piece"));
	// the thumbnail url is made absolute against the base url the caller gave
	CHECK_EQ(mangas[0].thumbnailUrl, std::string("http://127.0.0.1:4567/api/v1/manga/1/thumbnail"));

	// search.json: same shape, different results
	std::string srchJson = read(F + "search.json");
	std::vector<SuwayomiManga> srchMangas;
	CHECK_EQ(suwayomiParseSourceManga("http://127.0.0.1:4567", srchJson, srchMangas, hasMore, error), true);
	CHECK_EQ(srchMangas.empty(), false);
	// the search results include One Piece and a few titles that contain the search term
	bool foundOp = false;
	for (const SuwayomiManga& m : srchMangas)
		if (m.title == "One Piece") foundOp = true;
	CHECK_EQ(foundOp, true);

	// manga-chapters.json: a manga's details and its chapters, ordered for the series page
	std::string mcJson = read(F + "manga-chapters.json");
	SuwayomiMangaDetails manga;
	std::vector<SuwayomiChapter> chapters;
	CHECK_EQ(suwayomiParseMangaAndChapters("http://127.0.0.1:4567", mcJson, manga, chapters, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(manga.id, 1);
	CHECK_EQ(manga.title, std::string("One Piece"));
	CHECK_EQ(manga.author, std::string("Eiichiro Oda"));
	CHECK_EQ(manga.status, std::string("ONGOING"));
	CHECK_EQ(manga.thumbnailUrl, std::string("http://127.0.0.1:4567/api/v1/manga/1/thumbnail"));
	CHECK_EQ(manga.realUrl, std::string("https://mangaplus.shueisha.co.jp/titles/100020"));
	CHECK_EQ(manga.genre.size() >= (size_t)2, true);
	CHECK_EQ(chapters.empty(), false);
	// chapters are ordered by sourceOrder ascending (the first one in the fixture has sourceOrder:1)
	CHECK_EQ(chapters[0].id, 1);
	CHECK_EQ(chapters[0].name.find("Romance Dawn") != std::string::npos, true);
	CHECK_EQ(chapters[0].chapterNumber, 1.0);
	CHECK_EQ(chapters[0].scanlator, std::string("MANGA Plus"));
	CHECK_EQ(chapters[0].isRead, false);

	// pages.json: the page paths, each made absolute
	std::string pgJson = read(F + "pages.json");
	std::vector<std::string> pages;
	CHECK_EQ(suwayomiParsePages("http://127.0.0.1:4567", pgJson, pages, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(pages.size(), (size_t)17);
	CHECK_EQ(pages[0], std::string("http://127.0.0.1:4567/api/v1/manga/1/chapter/6/page/0"));
	CHECK_EQ(pages[16], std::string("http://127.0.0.1:4567/api/v1/manga/1/chapter/6/page/16"));

	// filters-mangadex.json: groups, and a tri state child. A Suwayomi tri state is one filter with its own
	// value, not a list: it becomes a one-option tri row, and its default comes from triDefault.
	std::string mdFiltJson = read(F + "filters-mangadex.json");
	std::vector<MangaFilter> mdDefs;
	CHECK_EQ(suwayomiParseFilters(mdFiltJson, mdDefs, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(mdDefs.size(), (size_t)12);
	CHECK_EQ(mdDefs[8].type, std::string("group"));
	CHECK_EQ(mdDefs[8].name, std::string("Content"));
	CHECK_EQ(mdDefs[8].children.size(), (size_t)2);
	CHECK_EQ(mdDefs[8].children[0].type, std::string("tri"));
	CHECK_EQ(mdDefs[8].children[0].name, std::string("Gore"));
	CHECK_EQ(mdDefs[8].children[0].options.size(), (size_t)1);
	std::vector<MangaFilterValue> mdVals = mangaFilterDefaults(mdDefs);
	CHECK_EQ(mdVals[8].children[0].tri.size(), (size_t)1);
	CHECK_EQ(mdVals[8].children[0].tri[0], 0);	// triDefault IGNORE
	mdVals[8].children[0].tri[0] = 2;			// exclude
	mdVals[5].sortBy = mdDefs[5].options[5].id;	// Relevance, as the fixture's sortDefault says
	mdVals[5].sortAsc = false;
	std::string mdInputs = suwayomiFilterInputsJson(mdDefs, mdVals);
	// a group child is the group's position with a nested groupChange; its own position is inside the group
	CHECK_EQ(mdInputs.find("\"position\":8,\"groupChange\":{\"position\":0,\"triState\":\"EXCLUDE\"}") != std::string::npos, true);
	// the sort left at the source's own default isn't sent (only what differs is: the engine starts from the defaults)
	CHECK_EQ(mdInputs.find("\"position\":5,") == std::string::npos, true);
	mdVals[5].sortAsc = true;
	CHECK_EQ(suwayomiFilterInputsJson(mdDefs, mdVals).find("\"position\":5,\"sortState\":{\"index\":5,\"ascending\":true}") != std::string::npos, true);
	// a group inside a group nests one groupChange further
	MangaFilter outer;
	outer.id = "outer";
	outer.type = "group";
	MangaFilter inner;
	inner.id = "inner";
	inner.type = "group";
	MangaFilter leaf;
	leaf.id = "leaf";
	leaf.type = "tri";
	leaf.options.push_back({"tri", "Leaf"});
	inner.children.push_back(leaf);
	outer.children.push_back(inner);
	std::vector<MangaFilter> nestedDefs{outer};
	std::vector<MangaFilterValue> nestedVals = mangaFilterDefaults(nestedDefs);
	nestedVals[0].children[0].children[0].tri[0] = 1;
	std::string nestedInputs = suwayomiFilterInputsJson(nestedDefs, nestedVals);
	CHECK_EQ(nestedInputs.find("\"position\":0,\"groupChange\":{\"position\":0,\"groupChange\":{\"position\":0,\"triState\":\"INCLUDE\"}}") != std::string::npos, true);

	// filtered-group.json: a search with the group changes above applied; the page still says there is more
	std::string groupJson = read(F + "filtered-group.json");
	std::vector<SuwayomiManga> groupMangas;
	bool groupMore = false;
	CHECK_EQ(suwayomiParseSourceManga("http://127.0.0.1:4567", groupJson, groupMangas, groupMore, error), true);
	CHECK_EQ(groupMore, true);
	CHECK_EQ(groupMangas.size(), (size_t)20);
	CHECK_EQ(groupMangas[0].id, 323);

	// a GraphQL error in a body that otherwise looks right is caught before the data is read
	CHECK_EQ(suwayomiParseExtensions("{\"errors\":[{\"message\":\"no extensions\"}]}", exts, error), false);
	CHECK_EQ(error, std::string("no extensions"));
}

// the Java extensions' store: a repository URL, the store's answer, an install's sources, and their persistence
static void testMangaJava()
{
	const std::string F = std::string(BP_TESTS_DIR) + "/fixtures/suwayomi/";
	auto read = [](const std::string& path) -> std::string
	{
		std::ifstream f(path);
		return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	};
	// a Tachiyomi index is index.pb or index.min.json; a Lua repository's index.json is not one
	CHECK_EQ(MangaJava::isRepoUrl("https://github.com/keiyoushi/extensions/raw/repo/index.pb"), true);
	CHECK_EQ(MangaJava::isRepoUrl("https://example.org/mihon/index.min.json"), true);
	CHECK_EQ(MangaJava::isRepoUrl("https://example.org/repo/index.json"), false);
	CHECK_EQ(MangaJava::isRepoUrl("not a url"), false);
	CHECK_EQ(MangaJava::sourceId("123"), std::string("java:123"));
	CHECK_EQ(MangaJava::suwayomiSourceId("java:123"), std::string("123"));

	char tmpl[] = "/tmp/bp-mangajava-XXXXXX";
	char* dir = mkdtemp(tmpl);
	CHECK_EQ(dir != nullptr, true);
	if (!dir) return;

	MangaJava m;
	std::vector<std::string> bodies;
	uint64_t next = 1, last = 0;
	m.setSubmit([&](const std::string& body) { bodies.push_back(body); last = next++; return last; });
	CHECK_EQ(m.load(dir), true);
	std::string error;
	const std::string url = "https://github.com/keiyoushi/extensions/raw/repo/index.pb";
	CHECK_EQ(m.addRepo(url, error), true);
	CHECK_EQ(error, std::string(""));
	CHECK_EQ(bodies.size(), (size_t)1);
	CHECK_EQ(bodies[0].find("addExtensionStore") != std::string::npos, true);
	CHECK_EQ(m.repos().size(), (size_t)1);
	CHECK_EQ(m.repos()[0].added, false);	// not written until the store answers
	CHECK_EQ(m.onAnswer(last, read(F + "add-store.json"), ""), true);	CHECK_EQ(m.repos()[0].name, std::string("Keiyoushi"));
	CHECK_EQ(m.repos()[0].added, true);
	{
		auto ev = m.takeEvents();
		CHECK_EQ(ev.size(), (size_t)1);
		CHECK_EQ(ev[0].kind == MangaJava::Event::RepoAdded, true);
		CHECK_EQ(ev[0].message, std::string("Keiyoushi"));
	}

	// install: the answer's sources become this package's sources (all nine language rows)
	const std::string pkg = "eu.kanade.tachiyomi.extension.all.mangaplus";
	CHECK_EQ(m.install(pkg, error), true);
	CHECK_EQ(m.busy(pkg), true);
	CHECK_EQ(m.onAnswer(last, read(F + "install.json"), ""), true);
	CHECK_EQ(m.busy(pkg), false);
	CHECK_EQ(m.sources().size(), (size_t)9);
	CHECK_EQ(m.source("java:1998944621602463790") != nullptr, true);
	CHECK_EQ(m.source("java:1998944621602463790")->lang, std::string("en"));
	CHECK_EQ(m.source("java:1998944621602463790")->pkgName, pkg);
	CHECK_EQ(m.source("java:1998944621602463790")->title(), std::string("MANGA Plus by SHUEISHA (EN)"));
	CHECK_EQ(m.extension(pkg) != nullptr, true);
	CHECK_EQ(m.extension(pkg)->isInstalled, true);
	CHECK_EQ(m.extension(pkg)->sourcesKnown && m.extension(pkg)->sources.size() == 9, true);
	{
		auto ev = m.takeEvents();
		CHECK_EQ(ev.size(), (size_t)1);
		CHECK_EQ(ev[0].kind == MangaJava::Event::Installed, true);
	}
	{
		// installed from a list fetched before: that list said "no sources, known" for it, and installed with none
		// is Can't load. The install's answer must bring its sources onto the listed extension (seen on the handheld)
		MangaJava m3;
		uint64_t l3 = 0;
		m3.setSubmit([&](const std::string&) { return ++l3; });
		CHECK_EQ(m3.load(std::string(dir) + "/m3"), true);
		m3.refreshExtensions();
		CHECK_EQ(m3.onAnswer(l3, "{\"data\":{\"fetchExtensions\":{\"extensions\":[{\"pkgName\":\"" + pkg +
			"\",\"name\":\"MANGA Plus\",\"lang\":\"all\",\"versionName\":\"1.4\",\"versionCode\":1,\"isNsfw\":false,"
			"\"isInstalled\":false,\"hasUpdate\":false,\"isObsolete\":false,\"iconUrl\":\"\",\"source\":{\"nodes\":[]}}]}}}", ""), true);
		CHECK_EQ(m3.extension(pkg) != nullptr && m3.extension(pkg)->sourcesKnown && m3.extension(pkg)->sources.empty(), true);
		CHECK_EQ(m3.install(pkg, error), true);
		CHECK_EQ(m3.onAnswer(l3, read(F + "install.json"), ""), true);
		const SuwayomiExt* x = m3.extension(pkg);
		CHECK_EQ(x != nullptr && x->isInstalled && x->sourcesKnown && x->sources.size() == 9, true);	// not Can't load
	}

	// save and load: the store's name and the sources stay (the extensions list itself is asked again)
	CHECK_EQ(m.save(), true);
	MangaJava m2;
	m2.setSubmit([&](const std::string&) { last = ++next; return last; });
	CHECK_EQ(m2.load(dir), true);
	CHECK_EQ(m2.repos().size(), (size_t)1);
	CHECK_EQ(m2.repos()[0].name, std::string("Keiyoushi"));
	CHECK_EQ(m2.sources().size(), (size_t)9);

	// uninstall: the answer need not carry a source list; its package's sources go
	CHECK_EQ(m2.uninstall(pkg, error), true);
	CHECK_EQ(m2.onAnswer(last, "{\"data\":{\"updateExtension\":{\"extension\":{\"pkgName\":\"" + pkg +
		"\",\"isInstalled\":false}}}}", ""), true);
	CHECK_EQ(m2.sources().empty(), true);

	// remove: removeExtensionStore is sent, and the row goes at once
	CHECK_EQ(m2.removeRepo(url, error), true);
	CHECK_EQ(m2.repos().empty(), true);
	CHECK_EQ(bodies.size(), (size_t)2);	// the add store and the install; m2's submit is its own

	{
		// an install / update / uninstall asked while the engine starts waits here, and is sent once it answers, in
		// order (the handheld: one asked while it loaded stayed Installing… for good)
		MangaJava q;
		bool ready = false;
		int64_t clock = 1000;
		std::vector<std::string> sent;
		uint64_t ql = 0;
		q.setSubmit([&](const std::string& body) { sent.push_back(body); return ++ql; });
		q.setReady([&] { return ready; });
		q.setClock([&] { return clock; });
		CHECK_EQ(q.load(std::string(dir) + "/q"), true);
		const std::string a = "pkg.a", b = "pkg.b", c = "pkg.c";
		CHECK_EQ(q.install(a, error), true);
		CHECK_EQ(q.uninstall(b, error), true);
		CHECK_EQ(sent.empty(), true);
		CHECK_EQ(q.queued(a) && q.busy(a) && q.queued(b), true);
		CHECK_EQ(q.install(a, error), false);	// one at a time
		CHECK_EQ(q.hasQueued(), true);
		ready = true;
		q.sendQueued();
		CHECK_EQ(sent.size(), (size_t)2);
		CHECK_EQ(sent[0].find(a) != std::string::npos && sent[1].find(b) != std::string::npos, true);
		CHECK_EQ(q.queued(a) || q.hasQueued(), false);
		CHECK_EQ(q.busy(a), true);	// sent: busy until its answer
		// a failed answer clears it and says why
		CHECK_EQ(q.onAnswer(1, "", "the server said no"), true);
		CHECK_EQ(q.busy(a), false);
		{
			auto ev = q.takeEvents();
			CHECK_EQ(ev.size() == 1 && ev[0].kind == MangaJava::Event::ActionFailed && ev[0].pkg == a, true);
		}
		// an answer that never comes: ended after SENT_MS
		clock += MangaJava::SENT_MS;
		CHECK_EQ(q.expire(), true);
		CHECK_EQ(q.busy(b), false);
		{
			auto ev = q.takeEvents();
			CHECK_EQ(ev.size() == 1 && ev[0].kind == MangaJava::Event::ActionFailed && ev[0].pkg == b, true);
		}
		// an engine that never comes: a waiting action ends after QUEUED_MS; one waiting when it fails ends at once
		ready = false;
		CHECK_EQ(q.update(c, error), true);
		CHECK_EQ(q.expire(), false);
		clock += MangaJava::QUEUED_MS;
		CHECK_EQ(q.expire(), true);
		CHECK_EQ(q.busy(c), false);
		CHECK_EQ(q.takeEvents().size(), (size_t)1);
		CHECK_EQ(q.install(c, error), true);
		q.failQueued("the manga engine didn't start");
		{
			auto ev = q.takeEvents();
			CHECK_EQ(ev.size() == 1 && ev[0].message.find("didn't start") != std::string::npos, true);
		}
		// a stop drops what was out and what waited, each with an event
		CHECK_EQ(q.install(a, error), true);
		ready = true;
		CHECK_EQ(q.install(c, error), true);
		q.cancelAll();
		CHECK_EQ(q.busy(a) || q.busy(c), false);
		CHECK_EQ(q.takeEvents().size(), (size_t)2);
		CHECK_EQ(sent.size(), (size_t)3);	// a, b, then c (the stopped one); nothing sent twice
	}
}

// the Java runtime's archive: a .tar.gz unpacked with only the rules the pinned one needs (docs/design/manga.md 6)
static void tarField(char* dst, size_t n, const std::string& s)
{
	size_t len = std::min(n, s.size());
	memcpy(dst, s.data(), len);
}

static std::string tarHeader(const std::string& name, unsigned mode, uint64_t size, char type,
	const std::string& link = "", const std::string& prefix = "")
{
	char h[512];
	memset(h, 0, sizeof h);
	tarField(h, 100, name);
	snprintf(h + 100, 8, "%07o", mode & 07777);
	snprintf(h + 108, 8, "%07o", 0);
	snprintf(h + 116, 8, "%07o", 0);
	snprintf(h + 124, 12, "%011llo", (unsigned long long)size);
	snprintf(h + 136, 12, "%011o", 0);
	h[156] = type;
	tarField(h + 157, 100, link);
	memcpy(h + 257, "ustar", 6);
	h[262] = '0';
	h[263] = '0';
	tarField(h + 265, 32, "root");
	tarField(h + 297, 32, "root");
	tarField(h + 345, 155, prefix);
	memset(h + 148, ' ', 8);
	unsigned sum = 0;
	for (size_t i = 0; i < sizeof h; i++) sum += (unsigned char)h[i];
	snprintf(h + 148, 8, "%06o", sum);
	h[154] = '\0';
	h[155] = ' ';
	return std::string(h, sizeof h);
}

static void tarAdd(std::string& tar, const std::string& name, char type, const std::string& data,
	unsigned mode = 0644, const std::string& link = "", const std::string& prefix = "")
{
	tar += tarHeader(name, mode, data.size(), type, link, prefix);
	if (!data.empty())
	{
		tar += data;
		tar.append((512 - data.size() % 512) % 512, '\0');
	}
}

static bool gzWriteFile(const std::string& path, const std::string& data)
{
	gzFile g = gzopen(path.c_str(), "wb");
	if (!g) return false;
	bool ok = data.empty() || gzwrite(g, data.data(), (unsigned)data.size()) == (int)data.size();
	return gzclose(g) == Z_OK && ok;
}

static std::string readWhole(const std::string& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void testTarX()
{
	char tmpl[] = "/tmp/bp-tarx-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string root = made, dest = root + "/out";

	std::string tar;
	tarAdd(tar, "top", '5', "", 0755);
	tarAdd(tar, "hello.txt", '0', "hello\n", 0644, "", "top");	// ustar's prefix field
	tarAdd(tar, "run.sh", '0', "#!/bin/sh\n", 0755, "", "top");
	// a name over 100 characters comes in a GNU long-name entry before its own header
	std::string longName = "top/" + std::string(120, 'a') + ".txt";
	std::string longData = longName;
	longData.push_back('\0');
	tarAdd(tar, "././@LongLink", 'L', longData);
	tarAdd(tar, "short", '0', "long", 0644);
	// symlinks and hard links are skipped, never made: the card is exFAT
	tarAdd(tar, "link", '2', "", 0777, "hello.txt", "top");
	tarAdd(tar, "hard", '1', "", 0644, "hello.txt", "top");
	tar.append(1024, '\0');
	std::string archive = root + "/a.tar.gz", why;
	CHECK_EQ(gzWriteFile(archive, tar), true);
	CHECK_EQ(extractTarGz(archive, dest, why), true);
	CHECK_EQ(why.empty(), true);
	CHECK_EQ(readWhole(dest + "/top/hello.txt"), std::string("hello\n"));
	CHECK_EQ(readWhole(dest + "/top/run.sh"), std::string("#!/bin/sh\n"));
	CHECK_EQ(readWhole(dest + "/" + longName), std::string("long"));
	struct stat st;
	CHECK_EQ(stat((dest + "/top/run.sh").c_str(), &st), 0);
	CHECK_EQ((st.st_mode & 0111) != 0, true);	// the archive's executable bit
	CHECK_EQ(stat((dest + "/top/hello.txt").c_str(), &st), 0);
	CHECK_EQ((st.st_mode & 0111) == 0, true);
	CHECK_EQ(access((dest + "/top/link").c_str(), F_OK), -1);
	CHECK_EQ(access((dest + "/top/hard").c_str(), F_OK), -1);

	// a path that climbs out is refused, not clipped, and nothing lands beside the folder
	std::string evilTar;
	tarAdd(evilTar, "../escape.txt", '0', "evil", 0644);
	evilTar.append(1024, '\0');
	std::string evilArchive = root + "/evil.tar.gz", evilDest = root + "/evil";
	CHECK_EQ(gzWriteFile(evilArchive, evilTar), true);
	CHECK_EQ(extractTarGz(evilArchive, evilDest, why), false);
	CHECK_EQ(why.empty(), false);
	CHECK_EQ(access((root + "/escape.txt").c_str(), F_OK), -1);

	// an absolute path is not under the folder either
	std::string absTar;
	tarAdd(absTar, "/abs.txt", '0', "abs", 0644);
	absTar.append(1024, '\0');
	std::string absArchive = root + "/abs.tar.gz", absDest = root + "/abs";
	CHECK_EQ(gzWriteFile(absArchive, absTar), true);
	CHECK_EQ(extractTarGz(absArchive, absDest, why), false);

	unlink((dest + "/top/hello.txt").c_str());
	unlink((dest + "/top/run.sh").c_str());
	unlink((dest + "/" + longName).c_str());
	rmdir((dest + "/top").c_str());
	rmdir(dest.c_str());
	rmdir(evilDest.c_str());
	rmdir(absDest.c_str());
	unlink(archive.c_str());
	unlink(evilArchive.c_str());
	unlink(absArchive.c_str());
	rmdir(root.c_str());
}

// the visualizers' lut and lut2 lookups (src/vizcache.h): made once, named by the expression, giving the same
// values as the expression; what can't or needn't be one stays as it was; the frame rate's rewrite
// pgmFileOk: a pattern file is ready only if its size, its header and its checksum all say so (a corrupt card left
// files of the right size holding other bytes: garbage, or another map's pixels, and the style never made them again)
static void testPgmFileOk()
{
	char dir[] = "/tmp/bp-pgmok-XXXXXX";
	if (!mkdtemp(dir)) return;
	const std::string d = dir;
	auto put = [&](const std::string& n, const std::string& s) {
		std::ofstream(d + "/" + n, std::ios::binary) << s;
		return d + "/" + n;
	};
	auto read = [](const std::string& p) {
		std::ifstream in(p, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	};
	// written by the one writer: the layout, and passes
	std::vector<unsigned char> px(12), px2(12), wide(24), rgb(12);
	for (int i = 0; i < 12; i++) px[i] = (unsigned char)(i * 20), px2[i] = (unsigned char)(255 - i * 20), rgb[i] = (unsigned char)(i * 7);
	for (int i = 0; i < 24; i++) wide[i] = (unsigned char)(i * 9);
	const std::string a = d + "/a.pgm", b = d + "/b.pgm", w16 = d + "/w16.pgm", ppm = d + "/c.ppm";
	CHECK_EQ(writePgmFile(a, 4, 3, 255, 1, px), true);
	CHECK_EQ(writePgmFile(b, 4, 3, 255, 1, px2), true);
	CHECK_EQ(writePgmFile(w16, 4, 3, 65535, 1, wide), true);
	CHECK_EQ(writePgmFile(ppm, 2, 2, 255, 3, rgb), true);
	CHECK_EQ(writePgmFile(d + "/short.pgm", 4, 4, 255, 1, px), false);	// (data of the wrong size: not written)
	const std::string good = read(a);
	CHECK_EQ(good.size(), pgmFileSize(4, 3));
	CHECK_EQ(good.rfind("P5\n# bp ", 0), (size_t)0);
	CHECK_EQ(good.substr(24, 11), std::string("\n4 3\n255\n") + std::string((const char*)px.data(), 2));
	CHECK_EQ(read(w16).size(), pgmFileSize(4, 3, 65535));
	CHECK_EQ(read(ppm).rfind("P6\n# bp ", 0) == 0 && read(ppm).size() == pgmFileSize(2, 2, 255, 3), true);
	CHECK_EQ(pgmFileOk(a, pgmFileSize(4, 3)), true);
	CHECK_EQ(pgmFileOk(w16, pgmFileSize(4, 3, 65535)), true);
	CHECK_EQ(pgmFileOk(ppm, pgmFileSize(2, 2, 255, 3)), true);
	// a good one read fresh (not just remembered from its write): the same bytes written again, passes
	usleep(20000);
	CHECK_EQ(pgmFileOk(put("a.pgm", good), good.size()), true);
	// one data byte flipped, same size: fails (its checksum), though it passed a moment ago
	std::string flipped = good;
	flipped[flipped.size() - 5] ^= 0x10;
	usleep(20000);
	CHECK_EQ(pgmFileOk(put("a.pgm", flipped), good.size()), false);
	// another map's whole file under this name (b's: the same size, whole in itself): fails, the checksum covers
	// the file's name too; and this one's header over another's pixels
	CHECK_EQ(pgmFileOk(b, good.size()), true);
	CHECK_EQ(pgmFileOk(put("a.pgm", read(b)), good.size()), false);
	CHECK_EQ(pgmFileOk(put("a.pgm", good.substr(0, good.size() - 12) + read(b).substr(good.size() - 12)), good.size()), false);
	CHECK_EQ(pgmFileOk(put("a.pgm", good), good.size()), true);
	// right size, other bytes; an old file (no checksum line), of its old size and of the new one
	CHECK_EQ(pgmFileOk(put("junk.pgm", std::string(good.size(), 'A')), good.size()), false);
	const std::string old = "P5\n4 3\n255\n" + std::string((const char*)px.data(), 12);
	CHECK_EQ(pgmFileOk(put("old.pgm", old), old.size()), false);
	CHECK_EQ(pgmFileOk(put("old2.pgm", old + std::string(good.size() - old.size(), '\n')), good.size()), false);
	// a header that doesn't match the size it should have; short; missing
	CHECK_EQ(pgmFileOk(a, pgmFileSize(4, 4)), false);
	CHECK_EQ(pgmFileOk(put("short.pgm", good.substr(0, 10)), good.size()), false);
	CHECK_EQ(pgmFileOk(d + "/none.pgm", good.size()), false);
	// remembered good, then changed in place (a byte flipped, same size): the new mtime is read again, and fails
	CHECK_EQ(pgmFileOk(a, good.size()), true);
	usleep(20000);
	{
		std::fstream f(a, std::ios::binary | std::ios::in | std::ios::out);
		f.seekp((std::streamoff)good.size() - 3);
		f.put((char)(good[good.size() - 3] ^ 1));
	}
	CHECK_EQ(pgmFileOk(a, good.size()), false);
	for (const char* n : {"a.pgm", "b.pgm", "w16.pgm", "c.ppm", "junk.pgm", "old.pgm", "old2.pgm", "short.pgm"})
		unlink((d + "/" + n).c_str());
	rmdir(d.c_str());
}

static void testVizCache()
{
	char dir[] = "/tmp/bp-vizcache-XXXXXX";
	if (!mkdtemp(dir)) return;
	const std::string d = dir;
	// a sprite-like lut2 (a palette by x, the art y where x is 0) and a palette lut, as the styles' are; a smooth one
	// (no quicker as a lookup); a short one (quick already)
	std::string pal2 = "if(eq(x,0),y", pal1 = "if(eq(val,0),0", close;
	for (int i = 1; i < 24; i++)
	{
		pal2 += ",if(eq(x," + std::to_string(i) + ")," + std::to_string((i * 37) % 256);
		pal1 += ",if(eq(val," + std::to_string(i) + ")," + std::to_string((i * 53) % 256);
		close += ")";
	}
	pal2 += ",128" + close + ")";
	pal1 += ",77" + close + ")";
	const std::string smooth = "clip(150+1.8*(x-150)+6*(x-y),0,252)";
	const std::string g = "[a] split [p] [q]; [p] [q] bplut2=c0='" + pal2 + "',split [r] [s]; [r] scale=8:8,bplut=c0='" + pal1 +
						  "' [t]; [s] [t] bplut2=c0='if(y,y,x)',bplut2=c0='" + smooth + "' [vo]";
	// plain: the markers gone, nothing else changed
	std::string plain = vizPlainLuts(g);
	CHECK_EQ(plain.find("bplut"), std::string::npos);
	CHECK_EQ(plain.find("[p] [q] lut2=c0='" + pal2 + "',split") != std::string::npos, true);
	CHECK_EQ(plain.find("scale=8:8,lut=c0='" + pal1 + "' [t]") != std::string::npos, true);
	// the keys: the short one isn't among them
	std::vector<std::string> keys = vizLutKeys(g);
	CHECK_EQ(keys.size(), (size_t)3);
	CHECK_EQ(keys[0], "2:" + pal2);
	CHECK_EQ(keys[1], "1:" + pal1);
	CHECK_EQ(vizLutFile(keys[0]).rfind("lut/", 0), (size_t)0);
	CHECK_EQ(vizLutFile(keys[0]) != vizLutFile(keys[1]) && vizLutFile(keys[0]) == vizLutFile("2:" + pal2), true);
	CHECK_EQ(vizLutFile(keys[0]).size(), std::string("lut/0123456789abcdef.txt").size());
	// not made yet, and asked to leave them: plain, and listed
	std::vector<std::string> missing;
	CHECK_EQ(vizCacheLuts(g, d, &missing), plain);
	CHECK_EQ(missing, keys);
	// made: the palettes as lookups that give every value of their tables; the smooth one as it was
	std::string c = vizCacheLuts(g, d);
	CHECK_EQ(c.find("bplut"), std::string::npos);
	CHECK_EQ(c.find(pal2), std::string::npos);
	CHECK_EQ(c.find(pal1), std::string::npos);
	CHECK_EQ(c.find("lut2=c0='" + smooth + "' [vo]") != std::string::npos, true);
	CHECK_EQ(c.find("[s] [t] lut2=c0='if(y,y,x)',lut2=c0=") != std::string::npos, true);
	auto read = [](const std::string& p) {
		std::ifstream in(p, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	};
	const std::string f2 = d + "/" + vizLutFile(keys[0]), f1 = d + "/" + vizLutFile(keys[1]), f3 = d + "/" + vizLutFile(keys[2]);
	std::string l2, l1, l3;
	CHECK_EQ(vizReadLut(d, keys[0], l2) && vizReadLut(d, keys[1], l1) && vizReadLut(d, keys[2], l3), true);
	CHECK_EQ(l3, std::string("="));
	// the file: "bplut <its name's hash> <checksum>\n" then the body
	CHECK_EQ(read(f2).rfind("bplut " + vizLutFile(keys[0]).substr(4, 16) + " ", 0), (size_t)0);
	CHECK_EQ(read(f2).size(), 6 + 16 + 1 + 16 + 1 + l2.size());
	CHECK_EQ(read(f3).substr(read(f3).size() - 2), std::string("\n="));
	CHECK_EQ(c.find("[p] [q] lut2=c0='" + l2 + "',split") != std::string::npos, true);
	CHECK_EQ(c.find("scale=8:8,lut=c0='" + l1 + "' [t]") != std::string::npos, true);
	std::vector<unsigned char> a, b;
	CHECK_EQ(vizLutTable("2:" + l2, a) && vizLutTable("2:" + pal2, b) && a == b, true);
	CHECK_EQ(vizLutTable("1:" + l1, a) && vizLutTable("1:" + pal1, b) && a == b, true);
	CHECK_EQ(b.size(), (size_t)256);
	CHECK_EQ((int)b[3], 159);
	CHECK_EQ((int)b[200], 77);
	CHECK_EQ(vizLutTable("2:" + pal2, a) && a.size() == 65536 && a[100 * 256 + 0] == 100 && a[100 * 256 + 2] == 74, true);
	// a second time: the same files, kept (not written again); one taken away: asked for again
	struct stat st1, st2;
	stat(f2.c_str(), &st1);
	unlink(f1.c_str());
	missing.clear();
	CHECK_EQ(vizCacheLuts(g, d, &missing).find(l2) != std::string::npos, true);
	CHECK_EQ(missing, std::vector<std::string>{keys[1]});
	CHECK_EQ(vizWriteLuts(missing, d), true);
	CHECK_EQ(vizCacheLuts(g, d, &missing), c);
	stat(f2.c_str(), &st2);
	CHECK_EQ(st1.st_ino == st2.st_ino && st1.st_mtime == st2.st_mtime, true);
	// damaged files (a corrupt card): each fails, is removed, and comes back made again. Another key's valid lookup
	// under this one's name (its whole file); a digit flipped in the body; a file from before the header line
	const std::string good2 = read(f2), good1 = read(f1);
	std::string body;
	std::ofstream(f2, std::ios::binary | std::ios::trunc) << good1;
	CHECK_EQ(vizReadLut(d, keys[0], body), false);
	CHECK_EQ(access(f2.c_str(), F_OK) != 0, true);
	std::string digit = good2;
	size_t at = digit.find_first_of("0123456789", 6 + 16 + 1 + 16 + 1);
	digit[at] = digit[at] == '9' ? '8' : (char)(digit[at] + 1);
	std::ofstream(f2, std::ios::binary | std::ios::trunc) << digit;
	CHECK_EQ(vizReadLut(d, keys[0], body), false);
	std::ofstream(f2, std::ios::binary | std::ios::trunc) << l2;	// (the old format: the body alone)
	CHECK_EQ(vizReadLut(d, keys[0], body), false);
	CHECK_EQ(access(f2.c_str(), F_OK) != 0, true);
	// the graph meanwhile: that one plain this time (not another's lookup), listed, then made again, the same
	std::ofstream(f2, std::ios::binary | std::ios::trunc) << good1;
	missing.clear();
	CHECK_EQ(vizCacheLuts(g, d, &missing).find("[p] [q] lut2=c0='" + pal2 + "',split") != std::string::npos, true);
	CHECK_EQ(missing, std::vector<std::string>{keys[0]});
	CHECK_EQ(vizWriteLuts(missing, d), true);
	CHECK_EQ(read(f2), good2);
	CHECK_EQ(vizCacheLuts(g, d), c);
	// what can't be a table: the size w, a NaN, a value past an int; such a file says "="
	CHECK_EQ(vizLutTable("2:x*w", a), false);
	CHECK_EQ(vizLutTable("2:0/0+x", a), false);
	CHECK_EQ(vizLutTable("1:val*1e12", a), false);
	CHECK_EQ(vizWriteLuts({"2:x*w"}, d), true);
	CHECK_EQ(vizReadLut(d, "2:x*w", body) && body == "=", true);
	CHECK_EQ(vizCacheLuts("[a] [b] bplut2=c0='x*w+y*h+x*x*0' [vo]", d), "[a] [b] lut2=c0='x*w+y*h+x*x*0' [vo]");
	// a style changed: its old files go, the others stay
	vizPruneLuts(d, {"[p] [q] bplut2=c0='" + pal2 + "' [vo]"});
	CHECK_EQ(access(f2.c_str(), F_OK) == 0 && access(f1.c_str(), F_OK) != 0 && access(f3.c_str(), F_OK) != 0, true);
	CHECK_EQ(access((d + "/" + vizLutFile("2:x*w")).c_str(), F_OK) != 0, true);
	unlink(f2.c_str());
	unlink((d + "/" + vizLutFile("2:x*w+y*h+x*x*0")).c_str());
	rmdir((d + "/lut").c_str());
	rmdir(dir);

	// the frame rate: a 60-a-second style at 30, as fast in seconds
	const std::string s60 = "[a] showfreqs=s=24x256:rate=60:colors=white,lagfun=decay=0.25,tmix=frames=30,"
							"crop=1:1:x='mod(floor(n*8/60),3)+n':y=0 [b]; color=black:s=1x2:r=60 [c]; "
							"[b] [c] overlay=x='sin(n/60)':y=0,lut=c0='n+1',scale=320:1 [vo]";
	CHECK_EQ(vizAtFps(s60, 60), s60);
	CHECK_EQ(vizAtFps(s60, 30), "[a] showfreqs=s=24x256:rate=30:colors=white,lagfun=decay=0.062500,tmix=frames=15,"
								"crop=1:1:x='mod(floor(floor(n*60/30)*8/60),3)+floor(n*60/30)':y=0 [b]; color=black:s=1x2:r=30 [c]; "
								"[b] [c] overlay=x='sin(floor(n*60/30)/60)':y=0,lut=c0='n+1',scale=320:1 [vo]");
	CHECK_EQ(vizAtFps(s60, 45).find("tmix=frames=23,") != std::string::npos, true);
	// a 30-a-second graph (Peaks, Circle) as it is
	const std::string s30 = "[a] showfreqs=rate=30,lagfun=decay=0.8679,crop=1:1:x='n':y=0 [vo]";
	CHECK_EQ(vizAtFps(s30, 45), s30);

	// the measured copy evened out, the heard one untouched; a graph without the head as it is
	const std::string sh = vizShapeInput("[aid1] asplit [ao] [a]; [a] showfreqs [vo]");
	CHECK_EQ(sh.find("[aid1] asplit [ao] [ashape]; [ashape] aformat="), (size_t)0);
	CHECK_EQ(sh.find("acompressor=") != std::string::npos && sh.find("highshelf=") != std::string::npos, true);
	CHECK_EQ(sh.substr(sh.size() - 24), " [a]; [a] showfreqs [vo]");
	CHECK_EQ(sh.find("[ao] ", sh.find("[ashape]")), std::string::npos);
	CHECK_EQ(vizShapeInput("[aid1] asplit [ao] [v]; [v] showwaves [vo]"), "[aid1] asplit [ao] [v]; [v] showwaves [vo]");
}

// an image's size from its header (the reader's strip sizes a long page's place before decoding it)
// the whole-file saves: written, written over, a missing folder fails with no .tmp left, the mode asked for
static void testFileSave()
{
	char tmpl[] = "/tmp/bp-filesave-XXXXXX";
	char* made = mkdtemp(tmpl);
	if (!made) { failures++; return; }
	std::string dir = made;
	auto slurp = [](const std::string& p) {
		std::ifstream in(p, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	};
	auto exists = [](const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; };
	for (int durable = 0; durable < 2; durable++)
	{
		auto save = [&](const std::string& p, const std::string& t) { return durable ? writeFileDurable(p, t) : writeFileAtomic(p, t); };
		std::string f = dir + (durable ? "/d.conf" : "/a.conf");
		CHECK_EQ(save(f, "one\n"), true);
		CHECK_EQ(slurp(f), std::string("one\n"));
		CHECK_EQ(save(f, std::string(100000, 'x')), true);
		CHECK_EQ(slurp(f).size(), size_t(100000));
		CHECK_EQ(save(f, "short"), true);	// shorter over longer: nothing of the old left
		CHECK_EQ(slurp(f), std::string("short"));
		CHECK_EQ(exists(f + ".tmp"), false);
		std::string bad = dir + "/nope/x.conf";
		CHECK_EQ(save(bad, "x"), false);
		CHECK_EQ(exists(bad + ".tmp"), false);
		CHECK_EQ(slurp(f), std::string("short"));	// (the others untouched)
	}
	CHECK_EQ(writeFileDurable(dir + "/secret", "k", 0600), true);
	struct stat st;
	CHECK_EQ(stat((dir + "/secret").c_str(), &st), 0);
	CHECK_EQ(int(st.st_mode & 0777), 0600);
	std::string cmd = "rm -rf " + dir;
	if (system(cmd.c_str())) {}
}

// the durable writer's slot: pure, one slot, the newest push replaces what wasn't taken yet
static void testWriteQueue()
{
	WriteSlot q;
	std::vector<FileWrite> out;
	CHECK_EQ(q.take(out), false);
	CHECK_EQ(q.full(), false);
	q.push({{"/a.conf", "one"}});
	CHECK_EQ(q.full(), true);
	CHECK_EQ(q.take(out), true);
	CHECK_EQ(out.size(), size_t(1));
	CHECK_EQ(out[0].path, std::string("/a.conf"));
	CHECK_EQ(out[0].text, std::string("one"));
	CHECK_EQ(out[0].mode, unsigned(0644));
	CHECK_EQ(q.full(), false);
	CHECK_EQ(q.take(out), false);
	// a burst: the first push's files are replaced whole, never mixed with the newer ones
	q.push({{"/a.conf", "old"}, {"/b.conf", "old"}});
	q.push({{"/a.conf", "new"}});
	CHECK_EQ(q.take(out), true);
	CHECK_EQ(out.size(), size_t(1));
	CHECK_EQ(out[0].path, std::string("/a.conf"));
	CHECK_EQ(out[0].text, std::string("new"));
	CHECK_EQ(q.full(), false);
}

static void testImageSize()
{
	for (const char* ext : {"jpg", "png", "gif"})
	{
		int w = 0, h = 0;
		std::string path = std::string(BP_TESTS_DIR) + "/fixtures/imagesize/tall." + ext;
		CHECK_EQ(imageSizeFile(path, w, h), true);
		CHECK_EQ(w, 720);
		CHECK_EQ(h, 9000);
	}
	int w = 0, h = 0;
	// a WebP's extended header (VP8X): width-1 and height-1 as 24-bit little-endian numbers
	uint8_t webp[30] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'X', 10, 0, 0, 0, 0, 0, 0, 0};
	webp[24] = (719) & 0xff; webp[25] = (719 >> 8) & 0xff; webp[26] = 0;
	webp[27] = (8999) & 0xff; webp[28] = (8999 >> 8) & 0xff; webp[29] = 0;
	CHECK_EQ(imageSize(webp, sizeof webp, w, h), true);
	CHECK_EQ(w, 720);
	CHECK_EQ(h, 9000);
	const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30};
	CHECK_EQ(imageSize(junk, sizeof junk, w, h), false);
	CHECK_EQ(imageSizeFile("/nonexistent/x.jpg", w, h), false);
}

// slider.h: a finger's place to a value (clamped, snapped, upright), the value's share, the pace of a costly target
static void testSlider()
{
	using namespace bp;
	// a plain 0..1 bar, 592 wide from 24 (the seek bar): the ends, the middle, past either end
	SliderRange unit{0, 1, 0};
	CHECK_EQ(sliderValueAt(24, 24, 592, unit), 0.0);
	CHECK_EQ(sliderValueAt(24 + 592, 24, 592, unit), 1.0);
	CHECK_EQ(sliderValueAt(24 + 296, 24, 592, unit), 0.5);
	CHECK_EQ(sliderValueAt(-500, 24, 592, unit), 0.0);
	CHECK_EQ(sliderValueAt(5000, 24, 592, unit), 1.0);
	CHECK_EQ(sliderValueAt(100, 24, 0, unit), 0.0);	// no track: no division
	// brightness in tenths, 10..100 over 100 units: snapped to the nearest ten, never under 10 or over 100
	SliderRange light{10, 100, 10};
	CHECK_EQ(sliderValueAt(0, 0, 100, light), 10.0);
	CHECK_EQ(sliderValueAt(100, 0, 100, light), 100.0);
	CHECK_EQ(sliderValueAt(50, 0, 100, light), 60.0);	// 55 -> 60 (halves round up)
	CHECK_EQ(sliderValueAt(48, 0, 100, light), 50.0);	// 53.2 -> 50
	CHECK_EQ(sliderValueAt(-9, 0, 100, light), 10.0);
	CHECK_EQ(sliderValueAt(900, 0, 100, light), 100.0);
	// the volume in fives over the quick settings' 164
	SliderRange vol{0, 100, 5};
	CHECK_EQ(sliderValueAt(82, 0, 164, vol), 50.0);
	CHECK_EQ(sliderValueAt(4, 0, 164, vol), 0.0);	// 2.4 -> 0
	CHECK_EQ(sliderValueAt(5, 0, 164, vol), 5.0);	// 3.05 -> 5
	// pages: 0..9 in ones (a 10-page chapter over 560)
	SliderRange pages{0, 9, 1};
	CHECK_EQ(sliderValueAt(0, 0, 560, pages), 0.0);
	CHECK_EQ(sliderValueAt(560, 0, 560, pages), 9.0);
	CHECK_EQ(sliderValueAt(280, 0, 560, pages), 5.0);	// 4.5 -> 5
	CHECK_EQ(sliderValueAt(30, 0, 560, pages), 0.0);
	CHECK_EQ(sliderValueAt(32, 0, 560, pages), 1.0);
	// steps that don't land on the top: the top is still reached, nothing past it
	SliderRange odd{0, 95, 10};
	CHECK_EQ(sliderValueAt(100, 0, 100, odd), 95.0);
	CHECK_EQ(sliderValueAt(92, 0, 100, odd), 90.0);
	CHECK_EQ(sliderSnap(1234, odd), 95.0);
	CHECK_EQ(sliderSnap(-3, odd), 0.0);
	// upright (an EQ band, 168..360 is +12..-12 dB): the top is the most, in whole dB, as round((264 - y) / 8)
	SliderRange db{-12, 12, 1};
	CHECK_EQ(sliderValueAt(168, 168, 192, db, true), 12.0);
	CHECK_EQ(sliderValueAt(360, 168, 192, db, true), -12.0);
	CHECK_EQ(sliderValueAt(264, 168, 192, db, true), 0.0);
	CHECK_EQ(sliderValueAt(240, 168, 192, db, true), 3.0);
	CHECK_EQ(sliderValueAt(100, 168, 192, db, true), 12.0);
	CHECK_EQ(sliderValueAt(470, 168, 192, db, true), -12.0);
	for (int y = 168; y <= 360; y++)
		if ((264 - y) % 8 != 4 && (264 - y) % 8 != -4)	// (but the exact halves, which round either way)
			CHECK_EQ(sliderValueAt(y, 168, 192, db, true), std::round((264 - y) / 8.0) + 0.0);
	// a slide, trackpad-style: the value moves on from where it was by the finger's travel (the whole track is the
	// whole range), clamped, snapped; upright, up is more
	CHECK_EQ(sliderMoveBy(0.5, 0, 560, SliderRange{0, 1, 0}), 0.5);
	CHECK_EQ(sliderMoveBy(0.5, 56, 560, SliderRange{0, 1, 0}), 0.6);
	CHECK_EQ(sliderMoveBy(0.5, -280, 560, SliderRange{0, 1, 0}), 0.0);
	CHECK_EQ(sliderMoveBy(0.9, 560, 560, SliderRange{0, 1, 0}), 1.0);
	CHECK_EQ(sliderMoveBy(0.1, -560, 560, SliderRange{0, 1, 0}), 0.0);
	CHECK_EQ(sliderMoveBy(4, 62, 560, pages), 5.0);	// 4 + 0.996 -> 5
	CHECK_EQ(sliderMoveBy(4, 20, 560, pages), 4.0);	// a small travel, under half a page: stays
	CHECK_EQ(sliderMoveBy(0, -24, 192, db, true), 3.0);	// 24 up on an EQ band: +3 dB
	CHECK_EQ(sliderMoveBy(0, 1000, 192, db, true), -12.0);
	// a held slider and its finger: within the slack nothing moves (a tap, a lift's shift); past it, it follows
	CHECK_EQ(sliderFollow(100, 100, 6), 100);
	CHECK_EQ(sliderFollow(100, 106, 6), 100);
	CHECK_EQ(sliderFollow(100, 94, 6), 100);
	CHECK_EQ(sliderFollow(100, 107, 6), 101);
	CHECK_EQ(sliderFollow(100, 300, 6), 294);
	CHECK_EQ(sliderFollow(100, 20, 6), 26);
	{
		// a drag to the right, then the fingertip rolls back 4 as it lifts: where the drag left it
		int at = 100;
		for (int f = 100; f <= 300; f += 7) at = sliderFollow(at, f, 6);
		int left = at;
		for (int f : {294, 292, 291}) at = sliderFollow(at, f, 6);	// (the drag ended with the finger at 296)
		CHECK_EQ(at, left);
	}
	// the share of the track a value is drawn at
	CHECK_EQ(sliderShare(55, light), 0.5);
	CHECK_EQ(sliderShare(10, light), 0.0);
	CHECK_EQ(sliderShare(500, light), 1.0);
	CHECK_EQ(sliderShare(3, SliderRange{4, 4, 0}), 0.0);
	// the pace: a cheap target hears each change once; a costly one nothing before its interval, then one per
	// interval, never the same value twice
	SliderPace each;
	each.start(1000, 0);
	CHECK_EQ(each.due(0.3, 1000), true);
	CHECK_EQ(each.due(0.3, 1001), false);
	CHECK_EQ(each.due(0.4, 1001), true);
	SliderPace paced;
	paced.start(1000, 100);
	CHECK_EQ(paced.due(0.3, 1000), false);	// a tap: only its lift is told
	CHECK_EQ(paced.due(0.3, 1099), false);
	CHECK_EQ(paced.due(0.3, 1100), true);
	CHECK_EQ(paced.due(0.5, 1150), false);
	CHECK_EQ(paced.due(0.5, 1200), true);
	CHECK_EQ(paced.due(0.5, 1400), false);	// heard already
	int sent = 0;
	paced.start(5000, 100);
	for (uint32_t t = 5000; t < 6000; t += 8)	// a finger moving every 8 ms for a second
		sent += paced.due(t / 1000.0, t);
	CHECK_EQ(sent <= 10, true);
	CHECK_EQ(sent >= 8, true);
}

// the built-in code pages (issue #12: no iconv tables on the handheld, every code page showed "?")
static void testCodePages()
{
	const std::string czech = "\xC4\x9B\xC5\xA1\xC4\x8D\xC5\x99\xC5\xBE\xC3\xBD\xC3\xA1\xC3\xAD\xC3\xA9";	// ěščřžýáíé
	const std::string cp1250 = "\xEC\x9A\xE8\xF8\x9E\xFD\xE1\xED\xE9", latin2 = "\xEC\xB9\xE8\xF8\xBE\xFD\xE1\xED\xE9";
	std::string out;
	CHECK(codePageToUtf8("CP1250", cp1250.data(), cp1250.size(), out));
	CHECK_EQ(out, czech);
	CHECK(codePageToUtf8("windows-1250", cp1250.data(), cp1250.size(), out));	// (uchardet's spelling)
	CHECK_EQ(out, czech);
	CHECK(codePageToUtf8("iso-8859-2", latin2.data(), latin2.size(), out));
	CHECK_EQ(out, czech);
	CHECK(utf8ToCodePage("cp1250", "Ah " + czech, out));	// (a search's text, back to the file's bytes)
	CHECK_EQ(out, "Ah " + cp1250);
	CHECK(!utf8ToCodePage("cp1250", "\xD0\x96", out));	// Ж isn't in it
	const std::string koi = "\xF0\xD2\xC9\xD7\xC5\xD4";
	CHECK(codePageToUtf8("KOI8-R", koi.data(), koi.size(), out));
	CHECK_EQ(out, std::string("\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"));	// Привет
	// an undefined byte: a mark, or false when strict (a subtitle's guess then tries the next page)
	CHECK(codePageToUtf8("cp1250", "\x81", 1, out));
	CHECK_EQ(out, std::string("\xEF\xBF\xBD"));
	CHECK(!codePageToUtf8("cp1250", "\x81", 1, out, true));
	CHECK(!knownCodePage("SHIFT_JIS"));	// (multi-byte: iconv's, where the system has it)
	CHECK(knownCodePage("cp852") && knownCodePage("IBM852") && knownCodePage("koi8-u"));
}

// View › Display on a song (docs/redesign "music-view"): one 452-tall page, four mode tiles 147 x 56 8 apart, twenty
// style tiles 117 x 56 6 apart five to a row, all inside the sheet above its hints; the cursor over both groups
static void testKitDisplayPage()
{
	using namespace lay;
	DisplayPage d = displayPage(20);
	CHECK_EQ(d.sheet.box.h, DISPLAY_H);
	CHECK_EQ(d.count(), 24);
	CHECK_EQ(d.mode[0].w, 147); CHECK_EQ(d.mode[0].h, 56); CHECK_EQ(d.mode[1].x - (d.mode[0].x + d.mode[0].w), 8);
	CHECK_EQ(d.style[0].w, 117); CHECK_EQ(d.style[1].x - (d.style[0].x + d.style[0].w), 6);
	CHECK_EQ(d.style[5].y - (d.style[0].y + d.style[0].h), 6); CHECK_EQ(d.style[5].x, d.style[0].x);
	CHECK_EQ(d.modesLabel.y >= d.sheet.head.y + d.sheet.head.h, true);
	CHECK_EQ(d.mode[0].y > d.modesLabel.y && d.styleLine.y > d.mode[0].y + d.mode[0].h && d.style[0].y > d.styleLine.y, true);
	CHECK_EQ(d.style[19].y + d.style[19].h <= d.sheet.hints.y, true);
	for (int i = 0; i < d.count(); i++)
	{
		CHECK_EQ(kitInside(d.item(i), PANEL_W, PANEL_H), true);
		if (i) CHECK_EQ(kitApart(d.item(i), d.item(i - 1)), true);
	}
	// keys: along a group, no wrap; DOWN from a mode to the style under it, UP back to the mode over it
	CHECK_EQ(displayMove(d, 0, Dir::Left), 0);
	CHECK_EQ(displayMove(d, 3, Dir::Right), 3);
	CHECK_EQ(displayMove(d, 0, Dir::Down), 4);	// Album art only -> Peaks
	CHECK_EQ(displayMove(d, 3, Dir::Down), 8);	// None -> the fifth style
	CHECK_EQ(displayMove(d, 4, Dir::Up), 0);
	CHECK_EQ(displayMove(d, 8, Dir::Up), 3);
	CHECK_EQ(displayMove(d, 8, Dir::Right), 9);	// (the styles run on across their rows)
	CHECK_EQ(displayMove(d, 4, Dir::Left), 4);
	CHECK_EQ(displayMove(d, 4, Dir::Down), 9);
	CHECK_EQ(displayMove(d, 23, Dir::Down), 23);
	CHECK_EQ(displayMove(d, 23, Dir::Right), 23);
	// a finger: the tile under it, -1 between them
	CHECK_EQ(displayAt(d, d.style[7].x + 5, d.style[7].y + 5), 11);
	CHECK_EQ(displayAt(d, d.mode[0].x + d.mode[0].w + 3, d.mode[0].y + 10), -1);
	// the final fifteen: three rows of five, inside the sheet over its hints, and the foot row (the Match
	// album art switch) under them, 10 below, clear of the hints
	DisplayPage f = displayPage(VIS_SHOWN_COUNT);
	CHECK_EQ(f.count(), 4 + 15);
	CHECK_EQ(f.style[10].y - (f.style[5].y + f.style[5].h), 6); CHECK_EQ(f.style[14].x, f.style[4].x);
	CHECK_EQ(f.style[0].y > f.styleLine.y && f.style[14].y + f.style[14].h <= f.sheet.hints.y, true);
	for (int i = 0; i < f.count(); i++)
	{
		CHECK_EQ(kitInside(f.item(i), PANEL_W, PANEL_H), true);
		if (i) CHECK_EQ(kitApart(f.item(i), f.item(i - 1)), true);
	}
	CHECK_EQ(f.foot.w > 0, true);
	CHECK_EQ(f.foot.h, DISPLAY_FOOT_H);
	CHECK_EQ(f.foot.y - (f.style[14].y + f.style[14].h), DISPLAY_FOOT_GAP);
	CHECK_EQ(f.foot.y + f.foot.h <= f.sheet.hints.y, true);
	// twenty styles: the sheet is full, no room for the foot (the switch lives in Settings only)
	CHECK_EQ(d.foot.w, 0);
	CHECK_EQ(displayMove(f, 4 + 9, Dir::Down), 4 + 14);
	CHECK_EQ(displayMove(f, 4 + 14, Dir::Down), 4 + 14);
	CHECK_EQ(displayAt(f, f.style[14].x + 5, f.style[14].y + 5), 4 + 14);
}

// a long name with no spaces breaks after - _ . / before it breaks mid-word; text with spaces breaks as it did
static void testTextWrapBreaks()
{
	std::string n = "edgar-rice-burroughs_a-fighting-man-of-mars.epub";
	auto width = [](size_t chars) { return [chars](const std::string& s) { return s.size() <= chars; }; };
	auto L = textwrap::lines(n, 4, width(20));
	CHECK_EQ(L.size(), (size_t)4);
	CHECK_EQ(L[0], std::string("edgar-rice-"));
	CHECK_EQ(L[1], std::string("burroughs_a-"));
	CHECK_EQ(L[2], std::string("fighting-man-of-"));
	CHECK_EQ(L[3], std::string("mars.epub"));
	// a word with no break mark is cut at the width; the last line holds the rest (the caller's "...")
	auto M = textwrap::lines("abcdefghijklmnopqrstuvwxyz", 2, width(10));
	CHECK_EQ(M[0], std::string("abcdefghij"));
	CHECK_EQ(M.size(), (size_t)2);
	// spaces first, as before
	auto S = textwrap::lines("the quick brown fox jumps over", 9, width(12));
	CHECK_EQ(S[0], std::string("the quick"));
	CHECK_EQ(S[1], std::string("brown fox"));
	CHECK_EQ(textwrap::breakAt("short", 9), (size_t)5);
	// the same title always gives the same cover; case and edge spaces make no other book; all eight grounds are reachable
	CHECK_EQ(bookcover::index("Dune"), bookcover::index("  dune "));
	bool seen[8] = {};
	for (int i = 0; i < 200; i++) seen[bookcover::index("Book " + std::to_string(i))] = true;
	for (bool b : seen) CHECK(b);
	CHECK(bookcover::ground("Dune").r == bookcover::ground("DUNE").r);
	CHECK_EQ((int)bookcover::kindOf("/a/b/Some.EPUB"), (int)bookcover::EPUB);
	CHECK_EQ((int)bookcover::kindOf("x.txt"), (int)bookcover::TXT);
	CHECK_EQ((int)bookcover::kindOf("cbz"), (int)bookcover::COMIC);
	CHECK_EQ((int)bookcover::kindOf("noext"), (int)bookcover::OTHER);
}

// the top panel's song layout (docs/redesign/components.md, Song layout): the drawings' numbers
static void testArtPlaceholder()
{
	// the preview's four names land on its four placements
	CHECK_EQ(artph::shape(240, "Yellow Album").variant, 0);
	CHECK_EQ(artph::shape(240, "Red Room").variant, 1);
	CHECK_EQ(artph::shape(240, "Wheel").variant, 2);
	CHECK_EQ(artph::shape(240, "Field Recordings").variant, 3);
	// whole: 72% centred; half out: 88%, centre on the edge's middle
	artph::Shape w = artph::shape(240, "Yellow Album");
	CHECK_EQ(w.record, 172); CHECK_EQ(w.band, 106); CHECK_EQ(w.label, 58); CHECK_EQ(w.hole, 12); CHECK_EQ(w.cx, 120); CHECK_EQ(w.cy, 120);
	artph::Shape b = artph::shape(240, "Red Room");
	CHECK_EQ(b.record, 212); CHECK_EQ(b.cx, 120); CHECK_EQ(b.cy, 240);
	// small: always whole, no band; at 30 the record 22, the label 8, the hole 2
	artph::Shape s = artph::shape(30, "Red Room");
	CHECK_EQ(s.variant, 0); CHECK_EQ(s.band, 0); CHECK_EQ(s.record, 22); CHECK_EQ(s.label, 8); CHECK_EQ(s.hole, 2);
	CHECK_EQ(artph::shape(63, "Wheel").variant, 0);
	// the same key, the same drawing; every diameter even
	CHECK_EQ(artph::shape(96, "x").variant == artph::shape(96, "x").variant, true);
	CHECK_EQ(artph::shape(120, "abc").record % 2, 0);
}

// ---- Match album art's pure half (artbackdrop.h): synthetic arts, the hue and the filters, the theme's stops and
// the cache's bytes ----
template <typename F>
static std::vector<uint8_t> artImage(int w, int h, F paint)
{
	std::vector<uint8_t> px((size_t)w * h * 4, 0);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			uint8_t* p = px.data() + ((size_t)y * w + x) * 4;
			p[3] = 255;
			paint(x, y, p);
		}
	return px;
}

static void testArtBackdrop()
{
	using namespace artbg;
	auto solid = [](uint8_t r, uint8_t g, uint8_t b) {
		return [=](int, int, uint8_t* p) { p[0] = r; p[1] = g; p[2] = b; };
	};
	// black, white and grey have nothing to give: no hue, and the theme's fallback
	int flat[3][3] = {{0, 0, 0}, {255, 255, 255}, {128, 128, 128}};
	for (auto& c : flat)
	{
		auto px = artImage(64, 48, solid(c[0], c[1], c[2]));
		Art a = artBackdrop(px.data(), 64, 48);
		CHECK_EQ(a.hasHue, false);
		CHECK_EQ((int)a.rgb.size(), W * H * 3);
		CHECK_EQ(a.l95top, c[0] == 0 ? 0 : (c[0] == 255 ? 255 : a.l95top));
		CHECK(a.l95low >= 0 && a.l95low <= 255);
		// the 5th percentile rides along (a light theme's half of the protection)
		CHECK(a.l5top >= 0 && a.l5top <= 255);
		CHECK(a.l5low >= 0 && a.l5low <= 255);
	}
	// a black art's picture is black; a white one's is white (its saturation is nothing to scale)
	{
		auto px = artImage(64, 48, solid(0, 0, 0));
		Art a = artBackdrop(px.data(), 64, 48);
		CHECK_EQ(a.l95top, 0);
		CHECK_EQ(a.l95low, 0);
		CHECK_EQ(a.l5top, 0);
		CHECK_EQ(a.l5low, 0);
		CHECK_EQ(a.rgb[0], 0);
	}
	{
		auto px = artImage(64, 48, solid(255, 255, 255));
		Art a = artBackdrop(px.data(), 64, 48);
		CHECK_EQ(a.l95top > 245, true);
		CHECK_EQ(a.l95low > 245, true);
		CHECK_EQ(a.l5top > 245, true);
		CHECK_EQ(a.l5low > 245, true);
	}
	// a neon green is over 85% saturation: dropped like a grey
	{
		auto px = artImage(64, 48, solid(0, 255, 0));
		CHECK_EQ(artBackdrop(px.data(), 64, 48).hasHue, false);
	}
	// one colour with a hue: orange (about 26 degrees)
	{
		auto px = artImage(64, 48, solid(200, 120, 60));
		Art a = artBackdrop(px.data(), 64, 48);
		CHECK_EQ(a.hasHue, true);
		CHECK(std::abs(a.hue - 26) <= 8);
		CHECK_EQ((int)a.rgb.size(), W * H * 3);
		CHECK(a.l95top > 40 && a.l95top < 160);
		CHECK(a.l95low > 40 && a.l95low < 160);
		// the 5th percentile is never above the 95th over the same band
		CHECK(a.l5top <= a.l95top);
		CHECK(a.l5low <= a.l95low);
	}
	// a two-colour art: the larger share (70% red) gives the hue, and the blur mixes them where they meet
	{
		auto px = artImage(64, 48, [](int x, int, uint8_t* p) {
			if (x < 45) { p[0] = 200; p[1] = 80; p[2] = 60; }
			else { p[0] = 60; p[1] = 90; p[2] = 200; }
		});
		Art a = artBackdrop(px.data(), 64, 48);
		CHECK_EQ(a.hasHue, true);
		CHECK(std::abs(a.hue - 9) <= 12);
		// the middle of the picture is no longer either colour alone (the blur crosses the split)
		size_t mid = ((size_t)60 * W + 80) * 3;
		CHECK(a.rgb[mid + 2] > 40);	// the blue side has reached the red
		CHECK(a.rgb[mid] > 60);
		// a two-tone art's darkest rows sit well under its brightest: both halves of the protection have work to do
		CHECK(a.l5top < a.l95top);
		CHECK(a.l5low < a.l95low);
	}
	// a tiny or empty art: the fallback, no picture
	{
		Art a = artBackdrop(nullptr, 0, 0);
		CHECK_EQ(a.hasHue, false);
		CHECK_EQ((int)a.rgb.size(), 0);
	}
}

static void testArtBackdropTheme()
{
	using namespace artbg;
	const ThemeColours dark{{0, 0, 0}, {18, 17, 22}, {232, 226, 211}, {171, 165, 151}, {255, 210, 63}};
	// a hue: the tinted ground, no fallback, five stops raised from VEIL_BASE
	Backdrop b = backdropFor(dark, 26, 40, 70, 10, 20);
	CHECK_EQ(b.fallback, false);
	CHECK_EQ(b.stop[0], b.ground);
	CHECK_EQ((int)b.stop[4].r, (int)b.ground.r);
	CHECK(b.veil[0] >= std::min(VEIL_BASE[0], VEIL_CAP) && b.veil[0] <= VEIL_CAP);
	CHECK(b.veil[1] >= std::min(VEIL_BASE[1], VEIL_CAP) && b.veil[1] <= VEIL_CAP);
	CHECK(b.veil[2] >= std::min(VEIL_BASE[2], VEIL_CAP) && b.veil[2] <= VEIL_CAP);
	CHECK(b.veil[3] >= std::min(VEIL_BASE[3], VEIL_CAP) && b.veil[3] <= VEIL_CAP);
	CHECK(b.veil[4] >= std::min(VEIL_BASE[4], VEIL_CAP) && b.veil[4] <= VEIL_CAP);
	// a white picture needs a deeper veil under the bar than a dark one; the 5th percentile (a light theme's
	// half) changes nothing here
	Backdrop bright = backdropFor(dark, 26, 250, 250, 240, 240);
	CHECK_EQ(bright.fallback, false);
	CHECK(bright.veil[2] > b.veil[2]);
	CHECK(bright.veil[4] >= b.veil[4]);
	CHECK_EQ(bright.veil[0], backdropFor(dark, 26, 250, 250, 0, 0).veil[0]);
	// no hue: the neutral gradient, the charcoal 35% to SURFACE at the top and BG at the foot
	Backdrop f = backdropFor(dark, -1, 0, 0, 0, 0);
	CHECK_EQ(f.fallback, true);
	CHECK(f.top.r > dark.bg.r);
	CHECK_EQ((int)f.bottom.r, (int)dark.bg.r);
	CHECK_EQ(f.veil[0], 0);
	// an accent with a colour of its own (blue) clashes with orange art: the fallback
	const ThemeColours blue{{0, 0, 0}, {18, 17, 22}, {232, 226, 211}, {171, 165, 151}, {0, 80, 220}};
	CHECK_EQ(backdropFor(blue, 26, 40, 70, 10, 20).fallback, true);
	// a grey accent has no hue of its own: no clash
	const ThemeColours grey{{0, 0, 0}, {18, 17, 22}, {232, 226, 211}, {171, 165, 151}, {128, 128, 128}};
	CHECK_EQ(backdropFor(grey, 26, 40, 70, 10, 20).fallback, false);
	// the art's own struct feeds the same function
	Art a;
	a.hasHue = true;
	a.hue = 26;
	a.l95top = 40;
	a.l95low = 70;
	a.l5top = 10;
	a.l5low = 20;
	CHECK_EQ(backdropFor(dark, a).fallback, false);
	// the light version (components.md "Match album art"): the Light palette's own values
	const ThemeColours light{{0xF7, 0xF4, 0xEC}, {0xFF, 0xFD, 0xF8}, {0x1B, 0x1A, 0x20}, {0x62, 0x5E, 0x56}, {0x7A, 0x52, 0x00}};
	Backdrop lb = backdropFor(light, 26, 240, 220, 40, 30);
	CHECK_EQ(lb.fallback, false);
	// the ground is the paper with the art's hue at S 34% / L 82% blended in: light, not the dark charcoal
	CHECK(lb.ground.r > 0xC0);
	CHECK(lb.ground.r >= lb.ground.b);
	CHECK_EQ(lb.stop[0], lb.ground);
	CHECK(lb.veil[0] >= std::min(VEIL_BASE[0], VEIL_CAP) && lb.veil[0] <= VEIL_CAP);
	CHECK(lb.veil[2] >= std::min(VEIL_BASE[2], VEIL_CAP) && lb.veil[2] <= VEIL_CAP);
	CHECK(lb.veil[4] >= std::min(VEIL_BASE[4], VEIL_CAP) && lb.veil[4] <= VEIL_CAP);
	// a dark art is whitened: its stop behind the title rises past the base (protection the other way round,
	// on the picture's 5th-percentile luminance), where a bright one leaves the base alone
	Backdrop lbDark = backdropFor(light, 26, 240, 220, 4, 4);
	CHECK(lbDark.veil[1] > VEIL_BASE[1]);
	CHECK(lb.veil[1] <= 96);
	Backdrop lbBright = backdropFor(light, 26, 240, 220, 235, 228);
	CHECK_EQ(lbBright.fallback, false);
	CHECK_EQ(lbBright.veil[1], VEIL_BASE[1]);
	CHECK(lbBright.veil[2] <= lb.veil[2]);
	// no hue: the fallback is the theme's plain ground (a gradient of one colour, so one fill)
	Backdrop lf = backdropFor(light, -1, 0, 0, 0, 0);
	CHECK_EQ(lf.fallback, true);
	CHECK_EQ(lf.top, light.bg);
	CHECK_EQ(lf.bottom, light.bg);
	CHECK_EQ(lf.veil[0], 0);
	// the clash rule holds in a light theme too: a blue accent, orange art, the plain ground
	const ThemeColours lightBlue{{0xF7, 0xF4, 0xEC}, {0xFF, 0xFD, 0xF8}, {0x1B, 0x1A, 0x20}, {0x62, 0x5E, 0x56}, {0, 80, 220}};
	Backdrop lc = backdropFor(lightBlue, 26, 240, 220, 40, 30);
	CHECK_EQ(lc.fallback, true);
	CHECK_EQ(lc.top, lightBlue.bg);
	// a theme whose paper and text sit too close for any veil (a pathological one, to pin the rule): nothing
	// of the art could show, so the plain ground
	const ThemeColours mid{{0x78, 0x78, 0x78}, {0x7A, 0x7A, 0x7A}, {0x70, 0x70, 0x70}, {0x71, 0x71, 0x71}, {0x72, 0x72, 0x72}};
	Backdrop lHard = backdropFor(mid, 26, 200, 200, 100, 100);
	CHECK_EQ(lHard.fallback, true);
	CHECK_EQ(lHard.top, mid.bg);
	CHECK_EQ(lHard.bottom, mid.bg);
}

// the backdrop as the top panel's page (composePage): the veil baked per row, the fallback a gradient, always opaque
static void testArtBackdropPage()
{
	using namespace artbg;
	const ThemeColours dark{{0, 0, 0}, {18, 17, 22}, {232, 226, 211}, {171, 165, 151}, {255, 210, 63}};
	// the fallback as a page: the neutral gradient, top to bottom, opaque
	Backdrop f = backdropFor(dark, -1, 0, 0, 0, 0);
	std::vector<uint8_t> pg = composePage(Art{}, f, W, 480);
	CHECK_EQ((int)pg.size(), W * 480 * 4);
	CHECK_EQ(pg[3], 255);
	CHECK_EQ(pg[0], f.top.r);
	size_t last = ((size_t)479 * W + W - 1) * 4;
	CHECK_EQ(pg[last], f.bottom.r);
	// the light theme's fallback is one colour all the way down (its plain ground)
	const ThemeColours light{{0xF7, 0xF4, 0xEC}, {0xFF, 0xFD, 0xF8}, {0x1B, 0x1A, 0x20}, {0x62, 0x5E, 0x56}, {0x7A, 0x52, 0x00}};
	Backdrop lf = backdropFor(light, -1, 0, 0, 0, 0);
	std::vector<uint8_t> lpg = composePage(Art{}, lf, W, 480);
	CHECK_EQ(lpg[0], lf.top.r);
	CHECK_EQ(lpg[last], lf.top.r);
	// a picture page: the veil's mix per row — the picture shows most at the top, the ground rules the foot
	Art a;
	a.hasHue = true;
	a.hue = 26;
	a.l95top = 60; a.l95low = 60; a.l5top = 50; a.l5low = 50;
	for (size_t i = 0; i < PIXELS; i++) a.rgb.push_back(200), a.rgb.push_back(100), a.rgb.push_back(40);
	Backdrop b = backdropFor(dark, a);
	CHECK_EQ(b.fallback, false);
	std::vector<uint8_t> ppg = composePage(a, b, W, 480);
	CHECK_EQ((int)ppg.size(), W * 480 * 4);
	CHECK_EQ(ppg[3], 255);
	int expectTop = 200 + (b.ground.r - 200) * b.veil[0] / 100;
	CHECK_EQ((int)ppg[0], expectTop);
	int expectFoot = 200 + (b.ground.r - 200) * b.veil[4] / 100;
	CHECK_EQ((int)ppg[((size_t)479 * W) * 4], expectFoot);
	// a row in the middle: the same two colours mixed at a veil between the bar's stop and the chips'
	int lo = 200 + (b.ground.r - 200) * b.veil[2] / 100, hi = 200 + (b.ground.r - 200) * b.veil[3] / 100;
	int midRow = (int)ppg[((size_t)240 * W) * 4];
	CHECK(midRow >= std::min(lo, hi) - 1 && midRow <= std::max(lo, hi) + 1);
	// nothing to draw: no page
	CHECK_EQ((int)composePage(a, b, 0, 480).size(), 0);
	// the tall canvas: the top panel's page (Upper) and the bottom's (Lower) are one picture — a picture that
	// darkens row by row meets itself across the seam, and the top's veil is flat at the first stop
	Art ramp = a;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			for (int c = 0; c < 3; c++) ramp.rgb[((size_t)y * W + x) * 3 + c] = (uint8_t)(240 - 2 * y);
	Backdrop rb = backdropFor(dark, ramp);
	std::vector<uint8_t> up = composePage(ramp, rb, W, 480, Half::Upper), lowp = composePage(ramp, rb, W, 480, Half::Lower);
	int seamUp = up[((size_t)479 * W) * 4], seamLow = lowp[0];
	CHECK(std::abs(seamUp - seamLow) <= 1);
	CHECK(up[0] > seamUp);	// (the picture's top is the canvas's top: lighter than the seam)
	CHECK(lowp[((size_t)479 * W) * 4] < seamLow);
	CHECK_EQ(BAND_ROW, 112);
	// a light theme lifts a dark saturated art to a pastel instead of burying it: a dark red-orange (L 0.26, S 0.51)
	// needs nearly the whole white veil as it is, far less once lifted, and the page keeps the art's hue
	const ThemeColours lightT{{0xF7, 0xF4, 0xEC}, {0xFF, 0xFD, 0xF8}, {0x1B, 0x1A, 0x20}, {0x62, 0x5E, 0x56}, {0x7A, 0x52, 0x00}};
	Art ember;
	ember.hasHue = true;
	ember.hue = 15;
	for (size_t i = 0; i < PIXELS; i++) ember.rgb.push_back(100), ember.rgb.push_back(48), ember.rgb.push_back(33);
	ember.l95top = ember.l95low = 20;
	ember.l5top = ember.l5low = 18;	// (relative luminance x 255 of that colour, about)
	Backdrop buried = backdropFor(lightT, ember.hue, ember.l95top, ember.l95low, ember.l5top, ember.l5low);
	Backdrop lifted = backdropFor(lightT, ember);
	CHECK_EQ(lifted.fallback, false);
	CHECK(lifted.lift);
	CHECK(lifted.veil[2] < buried.veil[2] && lifted.veil[4] < buried.veil[4]);	// (the base under the bar: 74 / 92 buried)
	CHECK(lifted.veil[4] <= 70);
	std::vector<uint8_t> lp = composePage(ember, lifted, W, 480, Half::Lower);
	const uint8_t* mid = &lp[((size_t)240 * W + W / 2) * 4];
	CHECK(mid[0] > mid[2] + 8);	// (still red-orange, not the paper's grey-white)
	// a dark theme is untouched by the lift
	CHECK(!backdropFor(dark, ember).lift);
}

static void testArtBackdropCache()
{
	using namespace artbg;
	Art a;
	a.hasHue = true;
	a.hue = 210;
	a.l95top = 40;
	a.l95low = 70;
	a.l5top = 12;
	a.l5low = 18;
	a.rgb.assign(PIXELS * 3, 7);
	a.rgb[0] = 1;
	a.rgb[PIXELS * 3 - 1] = 200;
	std::vector<uint8_t> bytes = encode(a);
	CHECK_EQ((int)bytes.size(), 7 + (int)PIXELS * 3);
	CHECK_EQ((int)bytes[0], (int)CACHE_VERSION);
	Art b;
	CHECK_EQ(decode(bytes.data(), bytes.size(), b), true);
	CHECK_EQ(b.hasHue, true);
	CHECK_EQ(b.hue, 210);
	CHECK_EQ(b.l95top, 40);
	CHECK_EQ(b.l95low, 70);
	CHECK_EQ(b.l5top, 12);
	CHECK_EQ(b.l5low, 18);
	CHECK_EQ(b.rgb.size(), a.rgb.size());
	CHECK_EQ((int)b.rgb[0], 1);
	CHECK_EQ((int)b.rgb[PIXELS * 3 - 1], 200);
	// a wrong length or version is not the file
	CHECK_EQ(decode(bytes.data(), bytes.size() - 1, b), false);
	std::vector<uint8_t> wrong = bytes;
	wrong[0] = 9;
	CHECK_EQ(decode(wrong.data(), wrong.size(), b), false);
	// no hue: the header's 0xFFFF
	a.hasHue = false;
	Art n;
	std::vector<uint8_t> nb = encode(a);
	CHECK_EQ(decode(nb.data(), nb.size(), n), true);
	CHECK_EQ(n.hasHue, false);
	CHECK_EQ(n.rgb.size(), a.rgb.size());
	// the name and the hash
	CHECK_EQ(cacheName(0x0123456789abcdefull), std::string("0123456789abcdef.bg"));
	CHECK_EQ(cachePath(1), std::string("artbg/0000000000000001.bg"));
	const uint8_t data[3] = {1, 2, 3};
	CHECK_EQ(fnv64(data, 3), fnv64(data, 3));
	CHECK(fnv64(data, 3) != fnv64(data, 2));
	CHECK(fnv64(data, 3) != 0);
	// LRU: four 6 MB files against 16 MB: the oldest two go, in their date's order
	const size_t mb = 1024u * 1024u;
	std::vector<CacheFile> files = {{"a", 6 * mb, 10}, {"b", 6 * mb, 30}, {"c", 6 * mb, 20}, {"d", 6 * mb, 40}};
	std::vector<size_t> drop = evict(files);
	CHECK_EQ((int)drop.size(), 2);
	CHECK_EQ((int)drop[0], 0);
	CHECK_EQ((int)drop[1], 2);
	// one file over the cap goes alone
	std::vector<CacheFile> one = {{"big", 20 * mb, 1}};
	CHECK_EQ((int)evict(one).size(), 1);
	// the catalog covers' cap: 41 files of 1 MB drop the one least recently used
	{
		std::vector<CacheFile> covers;
		for (int i = 0; i < 41; i++) covers.push_back({"c" + std::to_string(i), mb, (uint64_t)(100 - i)});
		covers[7].used = 1;
		std::vector<size_t> d = evict(covers, COVER_CACHE_CAP);
		CHECK_EQ((int)d.size(), 1);
		CHECK_EQ((int)d[0], 7);
	}
	// nothing to do under the cap; everything goes with a tiny cap
	CHECK_EQ((int)evict(files, 100 * mb).size(), 0);
	CHECK_EQ((int)evict(files, 0).size(), 4);
}

static void testArtBackdropSizes()
{
	// an art narrower than 4:3 is cropped top and bottom; a wide one left and right; both give a 160 x 120 picture
	using namespace artbg;
	auto px = artImage(80, 80, [](int, int, uint8_t* p) { p[0] = 180; p[1] = 100; p[2] = 70; });
	Art a = artBackdrop(px.data(), 80, 80);
	CHECK_EQ(a.hasHue, true);
	CHECK_EQ((int)a.rgb.size(), W * H * 3);
	auto wide = artImage(120, 60, [](int, int, uint8_t* p) { p[0] = 180; p[1] = 100; p[2] = 70; });
	Art w = artBackdrop(wide.data(), 120, 60);
	CHECK_EQ((int)w.rgb.size(), W * H * 3);
	// a 1 x 1 art still works (no crash, no hue from a single colour with no saturation)
	std::vector<uint8_t> one = {200, 100, 50, 255};
	Art s = artBackdrop(one.data(), 1, 1);
	CHECK_EQ(s.hasHue, true);
	CHECK_EQ((int)s.rgb.size(), W * H * 3);
}

// a group Copy / Move to or from a server: the job's logic with a stand-in for the one transfer
static void testXferGroup()
{
	std::vector<std::string> names = {"a.mkv", "b.mkv", "c.mkv"};
	const uint64_t sizes[3] = {100, 50, 25};
	std::atomic<uint64_t> done{0}, total{0};
	std::atomic<bool> cancel{false};
	XferProgress pr;
	pr.done = &done;
	pr.total = &total;
	pr.cancel = &cancel;
	// the stand-in: measures its item (the total grows by it), copies it, and asks "b" to be named "b (2)"
	auto one = [&](size_t i, std::string& name, XferProgress& p) {
		*p.total = p.totalBase + sizes[i];
		CHECK_EQ(p.doneBase, i == 0 ? 0u : i == 1 ? 100u : 150u);	// the bytes before it
		*p.done += sizes[i];
		if (i == 1) name = "b (2)";
		return std::string();
	};
	XferGroupResult r = xferGroup(names, pr, one);
	CHECK(r.error.empty());
	CHECK(!r.cancelled);
	CHECK_EQ(r.landed.size(), 3u);
	CHECK_EQ(r.landed[1].second, std::string("b (2)"));
	CHECK_EQ(done.load(), 175u);
	CHECK_EQ(total.load(), 175u);
	// a failure at the second stops there: the first stays, the third is not tried
	done = 0; total = 0;
	int tried = 0;
	r = xferGroup(names, pr, [&](size_t i, std::string& name, XferProgress& p) {
		tried++;
		if (i == 1) return std::string("The connection was lost: nothing was changed");
		return one(i, name, p);
	});
	CHECK_EQ(tried, 2);
	CHECK_EQ(r.landed.size(), 1u);
	CHECK(!r.error.empty());
	CHECK(!r.cancelled);
	// a cancel between items (what the Cancel key sets) stops before the next, and says so
	done = 0; total = 0;
	r = xferGroup(names, pr, [&](size_t i, std::string& name, XferProgress& p) {
		std::string e = one(i, name, p);
		if (i == 0) cancel = true;
		return e;
	});
	CHECK(r.cancelled);
	CHECK(r.error.empty());
	CHECK_EQ(r.landed.size(), 1u);
	// a cancel inside an item (the transfer answers "Cancelled...") is a cancel, not a failure
	cancel = false; done = 0; total = 0;
	r = xferGroup(names, pr, [&](size_t i, std::string&, XferProgress&) { return i == 0 ? std::string() : std::string("Cancelled: nothing was changed"); });
	CHECK(r.cancelled);
	CHECK_EQ(r.landed.size(), 1u);
	// nothing to do is done
	CHECK(xferGroup({}, pr, one).landed.empty());
}

static void testSongLayout()
{
	// the title lines are always on (no setting): Album art only, a long title: art 240 at the 40 margin, the text to 600
	SongLayout b = songLayout(true, 9999);
	CHECK_EQ(b.artS, 240); CHECK_EQ(b.artX, 40); CHECK_EQ(b.textX, 308); CHECK_EQ(b.textX + b.textW, 600); CHECK_EQ(b.midY, 240);
	CHECK_EQ(b.text, true);
	// a short title: the group centred on its real width (equal margins)
	SongLayout c = songLayout(true, 100);
	CHECK_EQ(c.artX, 640 - (c.textX + c.textW)); CHECK_EQ(c.textX - c.artX - c.artS, 28);
	// no lines measured yet (a title still unknown): the art alone, centred
	SongLayout a = songLayout(true, 0);
	CHECK_EQ(a.artX, (640 - a.artS - 28) / 2);
	// Art + visualizer: art 224 above the band, never into it
	SongLayout e = songLayout(false, 50);
	CHECK_EQ(e.artS, 224); CHECK_EQ(e.artY + e.artS <= SONG_BAND_TOP, true); CHECK_EQ(e.midY, 140);
	// a cut line fits its width and ends in the ellipsis; a short one is left alone
	std::string t = songFitText("The Long Way Round the Banana Grove (Live at the Peel)", 28, 280);
	CHECK_EQ(t.size() > 3 && t.compare(t.size() - 3, 3, "\xe2\x80\xa6") == 0, true);
	CHECK_EQ(songTextWidth(t, 28) <= 280 + 16, true);
	CHECK_EQ(songFitText("Sunny Peel", 28, 280), std::string("Sunny Peel"));
	// the art input swapped: a black still (laid over by the player), or the art placed once
	std::string g = visualizerGraphMarked(VIS_PEAKS, true, "");
	std::string black = vizPlaceArt(g, 0, 0, 0), placed = vizPlaceArt(g, 200, 20, 240);
	CHECK_EQ(black.find("[vid1]"), std::string::npos);
	CHECK_EQ(black.find("color=black:s=640x480:r=1:d=1,setsar=1") != std::string::npos, true);
	CHECK_EQ(placed.find("[vid1] scale=240:240:force_original_aspect_ratio=increase,crop=240:240,pad=640:480:200:20:black,setsar=1") != std::string::npos, true);
	std::string spec = vizPlaceArt(visualizerGraphMarked(VIS_SPECTRUM, true, ""), 0, 0, 0);
	CHECK_EQ(spec.find("[vid1]"), std::string::npos);
	// Peaks takes the theme: Yellow's numbers as before (yellow bars 193/57/158, cream caps 210/121/132, black
	// 16/128/128); Light's bars its ACCENT (#7A5200: Y 88) on its BG alone
	{
		const int was = theme::currentTheme();
		theme::setTheme(0);
		std::string y = visualizerGraphMarked(VIS_PEAKS_BANANA, false, "");
		CHECK_EQ(y.find(",193,16)") != std::string::npos && y.find("(y,254),210,") != std::string::npos, true);
		int light = -1;
		for (int i = 0; i < theme::themeCount(); i++)
			if (std::string(theme::themeId(i)) == "light") light = i;
		theme::setTheme(light);
		std::string l = visualizerGraphMarked(VIS_PEAKS_BANANA, false, "");
		theme::setTheme(0);
		CHECK_EQ(l != y, true);
		CHECK_EQ(l.find("lt(y,253),75,") != std::string::npos, true);
		CHECK_EQ(visualizerGraphMarked(VIS_PEAKS_BANANA, false, "") == y, true);
		theme::setTheme(was);
	}
	// on the theme's ground: the top coloured, the band's rows black again (one frame)
	std::string themed = vizPlaceArt(g, 0, 0, 0, "0xF4EFE3");
	CHECK_EQ(themed.find("color=0xF4EFE3:s=640x480:r=1:d=1,drawbox=x=0:y=280:w=640:h=200:c=black:t=fill,setsar=1") != std::string::npos, true);
	CHECK_EQ(vizPlaceArt(g, 200, 20, 240, "0x101010").find("pad=640:480:200:20:0x101010,drawbox") != std::string::npos, true);
}

static void testVideoCache()
{
	// the name: 16 hex digits, the same for the same file, another for another path, size or mtime
	std::string n = videoCacheName("/sd/Videos/a.mkv", 1000, 42);
	CHECK_EQ(n.size(), (size_t)16);
	CHECK(n.find_first_not_of("0123456789abcdef") == std::string::npos);
	CHECK_EQ(n, videoCacheName("/sd/Videos/a.mkv", 1000, 42));
	CHECK(n != videoCacheName("/sd/Videos/b.mkv", 1000, 42));
	CHECK(n != videoCacheName("/sd/Videos/a.mkv", 1001, 42));
	CHECK(n != videoCacheName("/sd/Videos/a.mkv", 1000, 43));
	VideoCacheFiles f = videoCacheFiles("/st/cache/videos", n);
	CHECK_EQ(f.meta, "/st/cache/videos/" + n + ".meta");
	CHECK_EQ(f.small, "/st/cache/videos/" + n + ".s.jpg");
	CHECK_EQ(f.large, "/st/cache/videos/" + n + ".l.jpg");

	// the facts round-trip, a tab or newline in a title made a space
	VideoMeta m;
	m.duration = 888.5;
	m.width = 1920;
	m.height = 818;
	m.vcodec = "h264";
	m.chapters = 8;
	m.audio = {{"eng", "ac3", "Main\tmix", 6}, {"ita", "aac", "", 2}};
	m.subs = {{"eng", "subrip", "", 0}, {"spa", "ass", "Signs\n", 0}, {"eng", "subrip", "SDH", 0}, {"fre", "", "", 0}};
	VideoMeta back;
	CHECK(parseVideoMeta(videoMetaText(m), back));
	CHECK(std::abs(back.duration - 888.5) < 0.001);
	CHECK_EQ(back.width, 1920);
	CHECK_EQ(back.height, 818);
	CHECK_EQ(back.vcodec, "h264");
	CHECK_EQ(back.chapters, 8);
	CHECK_EQ(back.audio.size(), (size_t)2);
	CHECK_EQ(back.audio[0].title, "Main mix");
	CHECK_EQ(back.audio[0].channels, 6);
	CHECK_EQ(back.subs.size(), (size_t)4);
	CHECK_EQ(back.subs[1].title, "Signs ");
	CHECK_EQ(back.fromPlayer, false);
	CHECK(!parseVideoMeta("", back));
	CHECK(!parseVideoMeta("duration\t3\n", back));	// no version line
	CHECK(parseVideoMeta("bp-video-meta 1\nlater\tthing\nduration\t3\n", back));	// a later line skipped
	CHECK(std::abs(back.duration - 3) < 0.001);

	// the top screen's words
	CHECK_EQ(videoPictureLabel(m), "H.264 \xC2\xB7 1920 \xC3\x97 818");
	CHECK_EQ(videoAudioLabel(m), "English 5.1, Italian");
	CHECK_EQ(videoSubsLabel(m), "English, Spanish + 1");	// (English once; French the one more)
	CHECK_EQ(videoLengthLabel(m), "14:48 \xC2\xB7 8 chapters");
	CHECK_EQ(videoLengthLabel(VideoMeta{}), "");
	CHECK_EQ(videoPictureLabel(VideoMeta{}), "");

	// mpv's track list as the cache keeps it
	std::vector<Track> tracks(4);
	tracks[0].type = TrackType::Video;
	tracks[0].codec = "hevc";
	tracks[0].w = 3840;
	tracks[0].h = 1606;
	tracks[1].type = TrackType::Audio;
	tracks[1].lang = "jpn";
	tracks[1].channels = 2;
	tracks[2].type = TrackType::Sub;
	tracks[2].lang = "eng";
	tracks[2].external = true;
	tracks[3].type = TrackType::Video;
	tracks[3].albumArt = true;
	VideoMeta fromMpv = videoMetaFromTracks(tracks, 60.2, 3);
	CHECK(fromMpv.fromPlayer);
	CHECK_EQ(fromMpv.vcodec, "hevc");
	CHECK_EQ(fromMpv.width, 3840);
	CHECK_EQ(fromMpv.audio.size(), (size_t)1);
	CHECK_EQ(fromMpv.subs.size(), (size_t)1);
	CHECK_EQ(fromMpv.chapters, 3);
	CHECK(parseVideoMeta(videoMetaText(fromMpv), back));
	CHECK(back.fromPlayer);

	// a frame kept as a JPEG comes back the same size and about the same colour
	PageImage img;
	img.w = 32;
	img.h = 18;
	img.rgba.assign((size_t)32 * 18 * 4, 0);
	for (size_t i = 0; i < (size_t)32 * 18; i++)
	{
		img.rgba[i * 4] = 200;
		img.rgba[i * 4 + 1] = 120;
		img.rgba[i * 4 + 2] = 40;
		img.rgba[i * 4 + 3] = 255;
	}
	std::string jpg = encodeJpeg(img);
	CHECK(jpg.size() > 100);
	PageImage dec = decodePage((const uint8_t*)jpg.data(), jpg.size(), 32);
	CHECK_EQ(dec.w, 32);
	CHECK_EQ(dec.h, 18);
	CHECK(std::abs((int)dec.rgba[0] - 200) < 8 && std::abs((int)dec.rgba[1] - 120) < 8);
	CHECK(encodeJpeg(PageImage{}).empty());
}

// Calibre's content server over mDNS (captured with dns-sd: "Books in calibre (on 192 port 8080)", 192.local, path=/opds)
static void testCalibreDiscovery()
{
	using namespace bp;
	auto p16 = [](std::string& s, unsigned v) { s += (char)(v >> 8); s += (char)(v & 255); };
	auto name = [](std::string& s, const std::string& n) {
		size_t a = 0;
		while (a < n.size())
		{
			size_t b = n.find('.', a);
			if (b == std::string::npos) b = n.size();
			s += (char)(b - a);
			s.append(n, a, b - a);
			a = b + 1;
		}
		s += '\0';
	};
	auto rec = [&](std::string& s, const std::string& n, unsigned type, const std::string& data) {
		name(s, n);
		p16(s, type);
		p16(s, 0x8001);
		p16(s, 0); p16(s, 120);
		p16(s, (unsigned)data.size());
		s += data;
	};
	const std::string inst = "Books in calibre (on 192 port 8080)._calibre._tcp.local";
	std::string ptr, srv, txt, a;
	name(ptr, inst);
	p16(srv, 0); p16(srv, 0); p16(srv, 8080);
	name(srv, "192.local");
	txt += (char)10; txt += "path=/opds";
	a += "\xC0\xA8"; a += "\x01\x1C";	// 192.168.1.28
	auto header = [&](std::string& s, unsigned an, unsigned ar) {
		p16(s, 0); p16(s, 0x8400); p16(s, 0); p16(s, an); p16(s, 0); p16(s, ar);
	};

	std::string pkt;
	header(pkt, 1, 3);
	rec(pkt, "_calibre._tcp.local", 12, ptr);
	rec(pkt, inst, 33, srv);
	rec(pkt, inst, 16, txt);
	rec(pkt, "192.local", 1, a);
	disc::CalibreFinder f;
	f.add(pkt, "192.168.1.28");
	auto found = f.result();
	CHECK_EQ(found.size(), (size_t)1);
	if (found.size() == 1)
	{
		CHECK_EQ(found[0].url, std::string("http://192.168.1.28:8080/opds"));
		CHECK_EQ(found[0].name, std::string("Books in calibre"));
	}
	CHECK_EQ(f.needSrv().size(), (size_t)0);

	// split answers: the PTR alone, then the SRV, with no A and no TXT (the sender's address and /opds stand in)
	std::string p1, p2;
	header(p1, 1, 0);
	rec(p1, "_calibre._tcp.local", 12, ptr);
	header(p2, 1, 0);
	rec(p2, inst, 33, srv);
	disc::CalibreFinder g;
	g.add(p1, "10.0.0.5");
	CHECK_EQ(g.needSrv().size(), (size_t)1);
	CHECK_EQ(g.result().size(), (size_t)0);
	g.add(p2, "10.0.0.5");
	CHECK_EQ(g.needSrv().size(), (size_t)0);
	auto gf = g.result();
	CHECK_EQ(gf.size(), (size_t)1);
	if (gf.size() == 1) CHECK_EQ(gf[0].url, std::string("http://10.0.0.5:8080/opds"));

	// a query, not a response, and garbage, find nothing
	std::string q = disc::dnsQuery("_calibre._tcp.local", 12, 0x8001);
	disc::CalibreFinder h;
	h.add(q, "1.2.3.4");
	h.add("xx", "1.2.3.4");
	CHECK_EQ(h.result().size(), (size_t)0);

	CHECK_EQ(disc::calibreName("Books in calibre (on 192 port 8080)._calibre._tcp.local"), std::string("Books in calibre"));
	CHECK_EQ(disc::calibreName("Books in calibre._calibre._tcp.local"), std::string("Books in calibre"));
	CHECK_EQ(disc::calibreName("Tony's library (on Mac port 8081)"), std::string("Tony's library"));
	CHECK_EQ(disc::calibreUrl("1.2.3.4", 8080, ""), std::string("http://1.2.3.4:8080/opds"));
	CHECK_EQ(disc::calibreUrl("1.2.3.4", 80, "opds/x"), std::string("http://1.2.3.4:80/opds/x"));
}

static void testTagText()
{
	using namespace bp;
	const std::string sjis = "\x83\x45\x83\x8B\x83\x67\x83\x89\x83\x7D\x83\x93\x83\x4B\x83\x43\x83\x41\x81\x5E" "ED2";
	CHECK_EQ(cleanTagText(sjis), std::string("\xE3\x82\xA6\xE3\x83\xAB\xE3\x83\x88\xE3\x83\xA9\xE3\x83\x9E\xE3\x83\xB3\xE3\x82\xAC\xE3\x82\xA4\xE3\x82\xA2\xEF\xBC\x8F" "ED2"));
	// IART: kanji, a space, kanji
	const std::string art = cleanTagText("\x8B\x65\x93\x63\x20\x92\x6D\x95\x46");
	CHECK_EQ(art.size(), (size_t)13);
	CHECK_EQ(art[3] != '\xEF', true);
	CHECK_EQ(cleanTagText("Caf\xE9 Del Mar"), std::string("Caf\xC3\xA9 Del Mar"));	// Latin-1
	CHECK_EQ(cleanTagText("Caf\xC3\xA9 \xE3\x82\xA6"), std::string("Caf\xC3\xA9 \xE3\x82\xA6"));	// UTF-8 stays
	CHECK_EQ(cleanTagText("plain"), std::string("plain"));
	CHECK_EQ(cleanTagText("\xB0\xA1\xB5\xD8\xC4\xE3"), std::string("\xE5\x95\x8A\xE5\x9C\xB0\xE4\xBD\xA0"));	// GBK (own tables)
	CHECK_EQ(cleanTagText("\xBB\x4F\xC6\x57\xAD\xB5\xBC\xD6"), std::string("\xE8\x87\xBA\xE7\x81\xA3\xE9\x9F\xB3\xE6\xA8\x82"));	// Big5
	CHECK_EQ(cleanTagText("\x8B\x65\xB1\xB6"), std::string("\xE8\x8F\x8A\xEF\xBD\xB1\xEF\xBD\xB6"));	// kanji + half-width katakana
	CHECK_EQ(cleanTagText("\xFF\xFE"), std::string("\xC3\xBF\xC3\xBE"));	// never invalid out
}

// The updater end to end on files (curl reads file:// URLs): a download that is checked, unpacked and staged, a damaged
// one, a cancelled one. 0.9.0 deleted the .sha256 between steps, so every real update failed "damaged"; nothing ran it
static bool updWait(bp::Updater& u, std::initializer_list<bp::Updater::State> want)
{
	for (int i = 0; i < 1000; i++)
	{
		for (auto w : want) if (u.state() == w) return true;
		usleep(10000);
	}
	return false;
}

static bool updExists(const std::string& p) { return access(p.c_str(), F_OK) == 0; }

static void testUpdaterDownload()
{
	char tmpl[] = "/tmp/bp-updtest-XXXXXX";
	std::string root = mkdtemp(tmpl);
	std::string pkg = root + "/BananaPlayer", src = root + "/src", rel = root + "/rel";
	auto sh = [&](const std::string& c) { return system(c.c_str()); };
	sh("mkdir -p '" + pkg + "' '" + src + "/BananaPlayer/bin' '" + rel + "'");
	sh("echo 0.0.1 > '" + pkg + "/VERSION'");
	sh("echo 9.9.9 > '" + src + "/BananaPlayer/VERSION'; echo x > '" + src + "/BananaPlayer/bin/banana-player'; echo x > '" + src + "/BananaPlayer/launch.sh'; echo x > '" + src + "/Banana Player.sh'");
	std::string zip = rel + "/BananaPlayer-9.9.9-aarch64.zip";
	CHECK_EQ(sh("cd '" + src + "' && zip -q -r '" + zip + "' BananaPlayer 'Banana Player.sh'"), 0);
	std::string good = bp::sha256File(zip);
	auto writeSha = [&](const std::string& h) { sh("echo '" + h + "  BananaPlayer-9.9.9-aarch64.zip' > '" + zip + ".sha256'"); };
	writeSha(good);
	std::string json = "{\"tag_name\":\"v9.9.9\",\"assets\":[{\"name\":\"BananaPlayer-9.9.9-aarch64.zip\",\"size\":1,\"browser_download_url\":\"file://" + zip +
		"\"},{\"name\":\"BananaPlayer-9.9.9-aarch64.zip.sha256\",\"size\":1,\"browser_download_url\":\"file://" + zip + ".sha256\"}]}";
	{ std::ofstream(rel + "/latest.json") << json; }
	setenv("BP_UPDATE_URL", ("file://" + rel + "/latest.json").c_str(), 1);

	std::string part = root + "/BananaPlayer-update.zip.part", staged = root + "/BananaPlayer.update";
	auto leftovers = [&] { return updExists(part) || updExists(part + ".sha256") || updExists(root + "/BananaPlayer.update.part"); };
	using S = bp::Updater::State;
	auto prime = [&](bp::Updater& u) {
		u.init(pkg, "0.0.1");
		CHECK(u.state() == S::Idle);
		u.check();
		CHECK(updWait(u, {S::Available, S::Failed}));
		CHECK(u.state() == S::Available);
		CHECK_EQ(u.available(), std::string("9.9.9"));
	};
	{	// good: staged whole, the part files gone
		bp::Updater u;
		prime(u);
		u.download();
		CHECK(updWait(u, {S::Ready, S::Failed}));
		CHECK(u.state() == S::Ready);
		CHECK_EQ(u.message(), std::string());
		CHECK(updExists(staged + "/BananaPlayer/VERSION"));
		CHECK(updExists(staged + "/BananaPlayer/bin/banana-player"));
		CHECK(!leftovers());
	}
	sh("rm -rf '" + staged + "'");
	{	// damaged: a wrong checksum stages nothing
		writeSha(std::string(64, '0'));
		bp::Updater u;
		prime(u);
		u.download();
		CHECK(updWait(u, {S::Ready, S::Failed}));
		CHECK(u.state() == S::Failed);
		CHECK(u.message().find("damaged") != std::string::npos);
		CHECK(!updExists(staged));
		CHECK(!leftovers());
		writeSha(good);
	}
	{	// cancelled: the zip's URL is a FIFO nobody writes, so its curl waits; cancel (as the page does) kills it
		std::string fifo = rel + "/slow.zip";
		sh("mkfifo '" + fifo + "'");
		std::string slow = json;
		for (size_t at; (at = slow.find("file://" + zip + "\"")) != std::string::npos;) slow.replace(at, ("file://" + zip).size(), "file://" + fifo);
		{ std::ofstream(rel + "/slow.json") << slow; }
		setenv("BP_UPDATE_URL", ("file://" + rel + "/slow.json").c_str(), 1);
		bp::Updater u;
		prime(u);
		u.download();
		for (int i = 0; i < 100 && u.state() == S::Downloading; i++)
		{
			usleep(100000);
			u.cancel();
		}
		CHECK(u.state() == S::Idle);
		CHECK(!leftovers());
		CHECK(!updExists(staged));
	}
	unsetenv("BP_UPDATE_URL");
	sh("rm -rf '" + root + "'");
}

int main()
{
	testMangaBookSpreadFirstMiddleLast();
	testMangaBookSpreadsInARowAndOddCounts();
	testMangaBookSpreadRtl();
	testMangaChapterTag();
	testMangaBookSpreadKnownLate();
	testMangaBookZoomSteps();
	testMangaBookZoomClampPairWithHinge();
	testMangaBookZoomClampSpreadNoHinge();
	testMangaBookZoomLonePage();
	testUpdaterDownload();
	testVideoCache();
	testSlider();
	testSongLayout();
	testXferGroup();
	testArtPlaceholder();
	testTextWrapBreaks();
	testArtBackdrop();
	testArtBackdropTheme();
	testArtBackdropPage();
	testArtBackdropCache();
	testArtBackdropSizes();
	testVizTheme();
	testVizSimple();
	testVizNative();
	testTitleMarquee();
	testKitDisplayPage();
	testFileSave();
	testWriteQueue();
	testImageSize();
	testPgmFileOk();
	testVizCache();
	testPicSubs();
	testTarX();
	testSessionNamed();
	testMatchVectors();
	testSessionFuzz();
	testCrashLog();
	testWeb();
	testTreeCopy();
	testChapters();
	testSpeed();
	testSubStyle();
	testSubtitleCodePages();
	testSettings();
	testSettingsTable();
	testThemes();
	testEq();
	testSoundFx();
	testResume();
	testPictureLook();
	testBookPlace();
	testPlaylist();
	testPlaylists();
	testPhoto();
	testUpdate();
	testBacklight();
	testKeyboard();
	testNet();
	testFtpList();
	testBrowser();
	testHistory();
	testRecentContext();
	testClock();
	testBattery();
	testIdleSleep();
	testSleepTimer();
	testSleepNextMs();
	testHasKana();
	testSleepLayout();
	testIncognitoLid();
	testLidSleepConf();
	testAspect();
	testTime();
	testDurations();
	testDurationFile();
	testMediaIndex();
	testCodePages();
	testMangaNames();
	testReaderFetchPlan();
	testSeekRun();
	testReaderFetchTargetFirst();
	testBrowserCheck();
	testPublicAddress();
	testDohQuery();
	testDohParseCname();
	testDohParseNoRecords();
	testDohParseNxdomain();
	testDohParseTruncated();
	testDohCache();
	testDohWantedFor();
	testMangaRemote();
	testMangaServers();
	testMangaKavitaKey();
	testHtmlDoc();
	testPageCache();
	testCoverCache();
	testDlQueue();
	testMangaDlRemove();
	testMangaRepo();
	testOpds();
	testCatalogs();
	testCbzWrite();
	testPageBook();
	testTextDoc();
	testEpub();
	testMangaSkipsBooks();
	testTextFind();
	testStorage();
	testPathMoved();
	testHistoryPerKind();
	testMangaWithin();
	testTrimCacheFolder();
	testMangaUiLogic();
	testMangaModeInLayout();
	testMangaModeKeptThroughBook();
	testMangaSeriesCache();
	testMangaFilters();
	testStickScroll();
	testScroller();
	testTextFlick();
	testLruCache();
	testVolumeStep();
	testPaged();
	testMangaStore();
	testMangaStoreLinkedDownloads();
	testMangaStoreBookmarks();
	testMangaLocal();
	testMangaNetFolders();
	testComicInfo();
	testPageDecode();
	testBands();
	testCbz();
	testStrip();
	testLabels();
	testKitLayout();
	testKitVariantStatus();
	testKitVariantMiniBar();
	testKitVariantFilters();
	testKitVariantForm();
	testKitVariantAlert();
	testKitVariantConfirm();
	testKitVariantBusy();
	testKitVariantKeyboard();
	testKitVariantVolume();
	testKitVariantTile();
	testKitVariantCards();
	testKitVariantEmpty();
	testKitVariantNotice();
	testKitVariantBars();
	testKitLayoutLists();
	testControlSheet();
	testKitLayoutReaders();
	testKitLayoutPages();
	testKitLayoutLibrary();
	testKitNewSectionRail();
	testConsoleLayout();
	testKitNewPreviewPane();
	testKitNewBookBar();
	testKitNewAway();
	testKitNewScreenOffWarn();
	testQuickPanel();
	testSessionNextPlace();
	testTrackList();
	testSuwayomi();
	testMangaJava();
	testTagText();
	testCalibreDiscovery();
	if (failures) fprintf(stderr, "%d failed\n", failures);
	else printf("core: all passed\n");
	return failures != 0;
}
