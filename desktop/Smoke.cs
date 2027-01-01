using System;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

partial class Explorer {
    void Smoke() {
        var temp = Directory.CreateTempSubdirectory("ExplorerTest");
        try {
            using (var writer = new BinaryWriter(File.Create(Path.Combine(temp.FullName, "rootfs.bin")))) {
                writer.Write("FLAT"u8); writer.Write(1); writer.Write(1); writer.Write(0L);
                writer.Write(0x41ed); writer.Write(new byte[36]);
            }
            Disk.Call("open", temp.FullName);
            foreach (var folder in new[] { "data", "system", "vendor", "etc", "mnt", "proc", "dev", "storage", "cache" })
                Disk.Call("mkdir", "", "/" + folder);
            Disk.Call("touch", "", "/build.prop");
            Disk.Call("chmod", "/build.prop", "", 420);
            Disk.Call("move", "/build.prop", "/default.prop");
            Disk.Call("flush");
            Start();
            if (left.Files.Items.Count != 10) throw new Exception("Listing failed");
            NewTab("/data"); History(left, true); Go("/"); ToggleSplit(); Activate(right); Go("/system");
            View("List"); View("Icons"); View("Details"); ToggleSplit();
            titleSearch.Text = "prop";
            if (left.Files.Items.Count != 1) throw new Exception("Filter failed");
            titleSearch.Clear();
            tags["/system"] = "Core";
            tags["/default.prop"] = "Config";
            pins.Add("/system"); pins.Add("/data");
            Reload();
            left.Files.SelectedIndex = 0;
            Sidebar();
            root.Measure(new Size(1360, 820));
            root.Arrange(new Rect(0, 0, 1360, 820));
            root.UpdateLayout();
            var image = new RenderTargetBitmap(1360, 820, 96, 96, PixelFormats.Pbgra32);
            image.Render(root);
            var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(image));
            using var output = File.Create("build/smoke.png"); png.Save(output);
            Disk.Call("close"); Disk.Call("open", temp.FullName);
            if (Disk.List("/").Count != 10) throw new Exception("Reopen failed");
            Disk.Call("delete", "/default.prop");
            Console.WriteLine("Desktop smoke passed");
        } finally { Disk.Call("close"); temp.Delete(true); }
    }
}
