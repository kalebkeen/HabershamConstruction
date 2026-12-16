// The one-file simulator: this small program with the zipped habershamExe folder behind it.
// The first start unpacks into a folder beside it (or in the user's local app data); later starts just run it.
// File end: zip bytes, 8-byte zip length, 8-byte "HABSIM01".
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("Habersham Phase 2 Simulator")]

class Part : Stream
{
	readonly Stream s; readonly long start, len; long pos;
	public Part(Stream s, long start, long len) { this.s = s; this.start = start; this.len = len; }
	public override bool CanRead { get { return true; } }
	public override bool CanSeek { get { return true; } }
	public override bool CanWrite { get { return false; } }
	public override long Length { get { return len; } }
	public override long Position { get { return pos; } set { pos = value; } }
	public override int Read(byte[] b, int o, int n)
	{
		n = (int)Math.Min(n, len - pos); if (n <= 0) return 0;
		s.Position = start + pos; n = s.Read(b, o, n); pos += n; return n;
	}
	public override long Seek(long o, SeekOrigin f) { return pos = f == SeekOrigin.Begin ? o : f == SeekOrigin.Current ? pos + o : len + o; }
	public override void Flush() { }
	public override void SetLength(long v) { throw new NotSupportedException(); }
	public override void Write(byte[] b, int o, int n) { throw new NotSupportedException(); }
}

static class Program
{
	const string Title = "Habersham Phase 2 Simulator", Folder = "Habersham Simulator";
	const string Main_ = @"Habersham4D\Binaries\Win64\Habersham4D.exe", Mark = "unpacked.txt";

	[STAThread]
	static int Main(string[] args)
	{
		Application.EnableVisualStyles();
		try
		{
			string me = Assembly.GetExecutingAssembly().Location;
			using (var f = new FileStream(me, FileMode.Open, FileAccess.Read, FileShare.Read))
			{
				var tail = new byte[16];
				f.Seek(-16, SeekOrigin.End); f.Read(tail, 0, 16);
				long len = BitConverter.ToInt64(tail, 0);
				if (Encoding.ASCII.GetString(tail, 8, 8) != "HABSIM01" || len <= 0 || len > f.Length - 16)
					throw new Exception("This file is incomplete. Please download or copy it again.");
				using (var zip = new ZipArchive(new Part(f, f.Length - 16 - len, len), ZipArchiveMode.Read))
				{
					string stamp; using (var r = new StreamReader(zip.GetEntry(Mark).Open())) stamp = r.ReadToEnd();
					string beside = Path.Combine(Path.GetDirectoryName(me), Folder);
					string local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), Folder);
					string dir = Ready(beside, stamp) ? beside : Ready(local, stamp) ? local : null;
					if (dir == null)
					{
						dir = CanWrite(beside, me) ? beside : local;
						if (!Unpack(zip, dir, stamp)) return 1;
					}
					if (!File.Exists(Path.Combine(dir, Main_)))
						throw new Exception("The main program is missing from\n" + dir + "\n\nAn antivirus program may have removed it. Allow it there, then start this file again.");
					Process.Start(new ProcessStartInfo(Path.Combine(dir, "Habersham4D.exe"), string.Join(" ", args)) { WorkingDirectory = dir, UseShellExecute = false });
				}
			}
			return 0;
		}
		catch (Exception e)
		{
			MessageBox.Show(e.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
			return 1;
		}
	}

	static bool Ready(string dir, string stamp)
	{
		string m = Path.Combine(dir, Mark);
		return File.Exists(m) && File.ReadAllText(m) == stamp && File.Exists(Path.Combine(dir, Main_));
	}

	static bool CanWrite(string dir, string me)
	{
		if (me.StartsWith(Path.GetTempPath(), StringComparison.OrdinalIgnoreCase) && Environment.GetEnvironmentVariable("HABSIM_TEST") == null) return false;   // opened inside a zip
		if (dir.Length > 110) return false;   // the files inside would pass Windows' 260-letter path limit
		try { Directory.CreateDirectory(dir); string t = Path.Combine(dir, "write.test"); File.WriteAllText(t, ""); File.Delete(t); return true; }
		catch { return false; }
	}

	static bool Unpack(ZipArchive zip, string dir, string stamp)
	{
		var form = new Form { Text = Title, ClientSize = new Size(440, 90), FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false, StartPosition = FormStartPosition.CenterScreen };
		var text = new Label { Text = "Getting ready for the first start. This takes about a minute.", Location = new Point(16, 14), AutoSize = true };
		var bar = new ProgressBar { Location = new Point(16, 44), Size = new Size(408, 22), Maximum = 1000 };
		form.Controls.Add(text); form.Controls.Add(bar);
		Exception error = null; bool done = false, stop = false; long total = 0, at = 0;
		foreach (var e in zip.Entries) total += e.Length;
		var work = new Thread(() =>
		{
			try
			{
				string root = Path.GetFullPath(dir) + "\\", mark = Path.Combine(dir, Mark);
				Directory.CreateDirectory(dir); File.Delete(mark);
				var buf = new byte[1 << 20];
				foreach (var e in zip.Entries)
				{
					if (e.FullName == Mark) continue;
					string to = Path.GetFullPath(Path.Combine(dir, e.FullName));
					if (!to.StartsWith(root, StringComparison.OrdinalIgnoreCase)) throw new Exception("Bad file name in the package.");
					Directory.CreateDirectory(Path.GetDirectoryName(to));
					using (var i = e.Open()) using (var o = File.Create(to))
						for (int n; (n = i.Read(buf, 0, buf.Length)) > 0; at += n) { if (stop) return; o.Write(buf, 0, n); }
				}
				File.WriteAllText(mark, stamp); done = true;
			}
			catch (Exception x) { error = x; }
		});
		var timer = new System.Windows.Forms.Timer { Interval = 100 };
		timer.Tick += (a, b) => { bar.Value = (int)Math.Min(1000, at * 1000 / Math.Max(1, total)); if (!work.IsAlive) { timer.Stop(); form.Close(); } };
		form.Shown += (a, b) => { work.Start(); timer.Start(); };
		form.ShowDialog();
		stop = true; work.Join();
		if (error != null) throw new Exception("Could not unpack the simulator into\n" + dir + "\n\n" + error.Message + "\n\nIf the simulator is open, close it first. It needs about 700 MB of free space.");
		return done;
	}
}
