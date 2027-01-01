using System;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.IO;
using System.Text.Json;

partial class Explorer {
    record FolderView(string View, string Sort, bool Desc);
    record Preferences(List<string> Pins, Dictionary<string, string> Tags, Dictionary<string, string[]> Spaces,
        Dictionary<string, FolderView> Folders, string[] Order, string[] Hidden, bool DarkTheme = true);
    Dictionary<string, FolderView> folders = new();
    string settingsFile;

    void Remember(Pane p) {
        var t = p.T;
        folders[t.Path] = new(t.View, t.Sort, t.Desc);
    }

    void Restore(Tab t) {
        if (folders.TryGetValue(t.Path, out var v)) {
            t.View = v.View; t.Sort = v.Sort; t.Desc = v.Desc;
        } else { t.View = "Details"; t.Sort = "Name"; t.Desc = false; }
    }

    IEnumerable<Button> Commands() => tools.Children.OfType<Button>();
    static string CmdName(Button b) => b.Tag as string ?? b.ToolTip as string ?? "";

    void ReadSettings() {
        folders.Clear();
        uint partition = 0;
        Disk.Call("parts", emit: (_, current, size, index, u, g) => { if (current == 1) partition = index; });
        var key = System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(source + "#" + partition));
        settingsFile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "VHDExplorer", Convert.ToHexString(key) + ".json");
        if (!File.Exists(settingsFile)) return;
        try {
            var v = JsonSerializer.Deserialize<Preferences>(File.ReadAllText(settingsFile));
            if (v?.Pins == null || v.Tags == null || v.Spaces == null || v.Folders == null || v.Hidden == null || v.Order == null) return;
            pins = v.Pins; tags = v.Tags; spaces = v.Spaces; folders = v.Folders;
            if (v.DarkTheme != darkTheme) {
                darkTheme = v.DarkTheme;
                ApplyThemeResources();
                BuildTitlebar();
            }
            foreach (string name in v.Order) {
                var b = Commands().FirstOrDefault(x => CmdName(x) == name);
                if (b == null) continue;
                tools.Children.Remove(b); tools.Children.Add(b);
                b.Visibility = v.Hidden.Contains(name) ? Visibility.Collapsed : Visibility.Visible;
            }
        } catch (Exception e) { message.Text = e.Message; }
    }

    void SaveSettings() {
        if (settingsFile == null) return;
        try {
            var data = new Preferences(pins, tags, spaces, folders,
                Commands().Select(CmdName).ToArray(),
                Commands().Where(b => b.Visibility != Visibility.Visible).Select(CmdName).ToArray(),
                darkTheme);
            Directory.CreateDirectory(Path.GetDirectoryName(settingsFile));
            File.WriteAllText(settingsFile, JsonSerializer.Serialize(data));
        } catch (Exception e) { Error(e); }
    }

    void Customize() {
        var panel = new StackPanel { Margin = new(18) };
        var window = new Window {
            Owner = this, Title = "Customize toolbar", Content = panel, SizeToContent = SizeToContent.WidthAndHeight,
            WindowStartupLocation = WindowStartupLocation.CenterOwner
        };
        ThemeDialog(window);
        void Draw() {
            panel.Children.Clear();
            panel.Children.Add(Text("Toolbar buttons", 14, true));
            foreach (var b in Commands().ToArray()) {
                var line = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 3) };
                var check = new CheckBox {
                    Content = CmdName(b), Width = 155, IsChecked = b.Visibility == Visibility.Visible,
                    VerticalAlignment = VerticalAlignment.Center, Foreground = BrushOf(Pal.Ink)
                };
                check.Click += (_, _) => b.Visibility = check.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
                line.Children.Add(check);
                void MoveBy(int step) {
                    int index = Math.Clamp(tools.Children.IndexOf(b) + step, 0, tools.Children.Count - 1);
                    tools.Children.Remove(b); tools.Children.Insert(index, b); Draw();
                }
                Btn(line, "↑", () => MoveBy(-1));
                Btn(line, "↓", () => MoveBy(1));
                panel.Children.Add(line);
            }
            var done = Btn(panel, "Done", window.Close, null, true);
            done.Margin = new Thickness(0, 12, 0, 0);
            done.HorizontalAlignment = HorizontalAlignment.Right;
        }
        Draw(); window.ShowDialog(); SaveSettings();
    }

    static void ExportEntry(Entry e, string folder) {
        var name = Valid(e.Name);
        if (name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || name.EndsWith('.') || name.EndsWith(' ') ||
            System.Text.RegularExpressions.Regex.IsMatch(name, @"^(CON|AUX|NUL|PRN|COM[0-9]|LPT[0-9])(\.|$)", System.Text.RegularExpressions.RegexOptions.IgnoreCase))
            throw new IOException("Unsupported Windows name: " + name);
        string dest = Path.Combine(folder, name);
        if (Path.Exists(dest)) throw new IOException("Already exists: " + dest);
        if (!e.Dir) { Disk.Call("preview", e.Full, dest); return; }
        Directory.CreateDirectory(dest);
        foreach (var child in Disk.List(e.Full)) ExportEntry(child, dest);
    }
}
