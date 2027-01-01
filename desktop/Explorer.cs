using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Data;
using System.Windows.Markup;
using System.Windows.Shell;
using Microsoft.Win32;

record Entry(string Full, bool Dir, ulong Bytes, uint Bits, uint Uid, uint Gid) {
    public string Name => Full.Split('/').Last();
    public string Type => (Bits & 0xf000) == 0xa000 ? "Link" : Dir ? "Folder" : Path.GetExtension(Name).TrimStart('.').ToUpperInvariant() is { Length: > 0 } ext ? ext : "File";
    public string Mode => Convert.ToString(Bits & 4095, 8).PadLeft(4, '0');
    public string Owner => $"{Uid} : {Gid}";
    public string Size => Dir ? "" : Format(Bytes);
    public static string Format(ulong n) =>
        n < 1024 ? $"{n} B" :
        n < 1048576 ? $"{n / 1024d:N1} KB" :
        n < 1073741824 ? $"{n / 1048576d:N1} MB" :
        n < 1099511627776 ? $"{n / 1073741824d:N2} GB" :
        $"{n / 1099511627776d:N2} TB";
    public ImageSource Artwork => Dir ? Icons.Folder : FileArt(Name, Type);
    public string Label { get; set; } = "";
    public Visibility HasLabel => string.IsNullOrEmpty(Label) ? Visibility.Collapsed : Visibility.Visible;
    public Brush LabelBrush => new SolidColorBrush((Color)ColorConverter.ConvertFromString(TagHex(Label)));
    static string TagHex(string tag) {
        if (string.IsNullOrEmpty(tag)) return "#2EA043";
        string[] c = ["#2EA043", "#D97742", "#3B82F6", "#A855F7", "#EC4899"];
        int h = 0; foreach (char ch in tag) h = (h * 31 + ch) & 0x7fffffff;
        return c[h % c.Length];
    }
    static DrawingImage Art(string fill, string path, string top, string highlight) {
        var g = new DrawingGroup();
        using (var dc = g.Open()) {
            dc.DrawGeometry((Brush)new BrushConverter().ConvertFromString(fill), null, Geometry.Parse(path));
            dc.DrawGeometry((Brush)new BrushConverter().ConvertFromString(top), null, Geometry.Parse(highlight));
        }
        var image = new DrawingImage(g); image.Freeze(); return image;
    }
    static DrawingImage FileArt(string name, string type) {
        if (type is "PNG" or "JPG" or "JPEG" or "WEBP" or "GIF" or "BMP") return Icons.ImageDoc;
        if (type is "SH" or "SO" or "ELF" or "BIN" || name.EndsWith(".rc")) return Icons.ScriptDoc;
        if (type is "ZIP" or "TAR" or "GZ" or "XZ" or "APK" or "JAR") return Icons.ArchiveDoc;
        if (type is "JSON" or "XML" or "CONF" or "PROP" or "TXT" or "MD") return Icons.ConfigDoc;
        return Icons.Document;
    }
    static class Icons {
        public static readonly DrawingImage Folder = Art("#D9902B", "M0 4 Q0 2 2 2 H9 L12 5 H22 Q24 5 24 7 V18 Q24 21 21 21 H3 Q0 21 0 18 Z", "#F5BE4F", "M0 8 H24 V19 Q24 21 22 21 H2 Q0 21 0 19 Z");
        public static readonly DrawingImage Document = Art("#5B8DEF", "M3 0 H15 L21 6 V24 H3 Z", "#DCE8FF", "M6 10 H18 V12 H6 Z M6 15 H15 V17 H6 Z");
        public static readonly DrawingImage ImageDoc = Art("#A855F7", "M3 0 H15 L21 6 V24 H3 Z", "#F3E8FF", "M6 18 L10 13 L13 16 L16 12 L19 18 Z");
        public static readonly DrawingImage ScriptDoc = Art("#2EA043", "M3 0 H15 L21 6 V24 H3 Z", "#DCFCE7", "M7 10 L11 13 L7 16 M12 16 H17");
        public static readonly DrawingImage ArchiveDoc = Art("#D97742", "M3 0 H15 L21 6 V24 H3 Z", "#FFEDD5", "M10 6 H14 V10 H10 Z M10 12 H14 V16 H10 Z");
        public static readonly DrawingImage ConfigDoc = Art("#64748B", "M3 0 H15 L21 6 V24 H3 Z", "#E2E8F0", "M6 10 H18 V12 H6 Z M6 15 H16 V17 H6 Z");
    }
}

static class Disk {
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public delegate void Emit([MarshalAs(UnmanagedType.LPUTF8Str)] string name, int dir, ulong bytes, uint mode, uint uid, uint gid);
    [DllImport("ExplorerFS.dll", CallingConvention = CallingConvention.Cdecl)]
    static extern IntPtr run(string cmd, [MarshalAs(UnmanagedType.LPUTF8Str)] string a, [MarshalAs(UnmanagedType.LPUTF8Str)] string b, uint n, Emit emit);
    public static string Call(string cmd, string a = "", string b = "", uint n = 0, Emit emit = null) {
        var msg = Marshal.PtrToStringUTF8(run(cmd, a, b, n, emit)) ?? "";
        if (msg != "" && cmd is not ("describe" or "detect" or "exists")) throw new IOException(msg);
        return msg;
    }
    public static string Join(string path, string name) => path.TrimEnd('/') + "/" + name;
    public static List<Entry> List(string path) {
        List<Entry> rows = new();
        Call("list", path, emit: (name, d, s, m, u, g) => rows.Add(new(Join(path, name), d != 0, s, m, u, g)));
        return rows;
    }
}

class Tab {
    public string Path = "/", Query = "", Sort = "Name", View = "Details";
    public bool Desc;
    public Stack<string> Back = new(), Next = new();
    public List<Entry> Rows = new();
}

class Pane {
    public List<Tab> Tabs = [new()];
    public Tab T;
    public ListView Files = new() { SelectionMode = SelectionMode.Extended, BorderThickness = new(0), Background = Brushes.Transparent, AllowDrop = true };
    public DockPanel Body = new();
    public StackPanel Crumbs = new() { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
    public TextBox Search = new();
    public TextBlock Status = new();
    public Pane() { T = Tabs[0]; }
    public Entry[] Pick => Files.SelectedItems.Cast<Entry>().ToArray();
}

partial class Explorer : Window {
    [STAThread]
    public static void Main() {
        var app = new Application();
        if (Array.IndexOf(Environment.GetCommandLineArgs(), "--smoke") >= 0) {
            try { new Explorer().Smoke(); }
            catch (Exception e) { Console.Error.WriteLine(e); Environment.ExitCode = 1; }
            return;
        }
        app.Run(new Explorer());
    }

    DockPanel root = new(), work = new(), titlebar = new();
    StackPanel places = new(), info = new(), tools = new() { Orientation = Orientation.Horizontal }, tabList = new() { Orientation = Orientation.Horizontal };
    TextBlock message = new(), searchPlaceholder = new();
    TextBox titleSearch = new();
    Button maxBtn;
    Border mainCard = new(), sidebarWrap = new(), inspectorWrap = new(), crumbPill = new();
    Grid grid = new();
    Pane left, right, active;
    bool mounted, busy, split, inspector = true, sidebarVisible = true, hidden = true, cut, closing, syncingSearch;
    string source = "";
    List<string> pins = new(), shelf = new(), clip = new();
    Dictionary<string, string> tags = new();
    Dictionary<string, string[]> spaces = new();
    Stack<(string from, string to)> undo = new(), redo = new();

    static void Place(DockPanel parent, UIElement child, Dock side) {
        DockPanel.SetDock(child, side);
        parent.Children.Add(child);
    }

    static TextBlock Text(string text, double size = 13, bool bold = false, string brushKey = "InkBrush") {
        var tb = new TextBlock {
            Text = text,
            FontSize = size,
            FontWeight = bold ? FontWeights.SemiBold : FontWeights.Normal,
            TextWrapping = TextWrapping.Wrap,
            TextTrimming = TextTrimming.CharacterEllipsis
        };
        tb.SetResourceReference(TextBlock.ForegroundProperty, brushKey);
        return tb;
    }

    static ScrollViewer Scroll(UIElement element, bool horizontal = false) => new() {
        Content = element,
        HorizontalScrollBarVisibility = horizontal ? ScrollBarVisibility.Auto : ScrollBarVisibility.Disabled,
        VerticalScrollBarVisibility = horizontal ? ScrollBarVisibility.Disabled : ScrollBarVisibility.Auto
    };

    Button IconBtn(Panel panel, string iconData, Action click, string tip, string tagName = null, bool activeState = false, double iconSize = 15) {
        var b = new Button {
            ToolTip = tip,
            Tag = tagName ?? tip,
            Padding = new Thickness(7, 6, 7, 6),
            Margin = new Thickness(1, 0, 1, 0),
            Content = MakeIcon(iconData, iconSize, activeState ? Pal.Accent : null)
        };
        if (activeState) b.SetResourceReference(BackgroundProperty, "SurfaceHoverBrush");
        b.Click += (_, _) => Safe(click);
        panel.Children.Add(b);
        return b;
    }

    Button Btn(Panel panel, string label, Action click, string tip = null, bool primary = false, string iconData = null) {
        var row = new StackPanel { Orientation = Orientation.Horizontal };
        if (iconData != null) {
            var ic = MakeIcon(iconData, 14, primary ? Pal.AccentText : null);
            ic.Margin = new Thickness(0, 0, 8, 0);
            row.Children.Add(ic);
        }
        var txt = new TextBlock { Text = label, FontSize = 13, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
        if (primary) txt.SetResourceReference(TextBlock.ForegroundProperty, "AccentTextBrush");
        else txt.SetResourceReference(TextBlock.ForegroundProperty, "InkBrush");
        row.Children.Add(txt);

        var b = new Button {
            Content = row,
            ToolTip = tip ?? label,
            Padding = new Thickness(10, 6, 10, 6),
            Margin = new Thickness(0, 1, 0, 1),
            HorizontalContentAlignment = HorizontalAlignment.Left
        };
        if (primary) {
            b.SetResourceReference(BackgroundProperty, "AccentBrush");
            b.SetResourceReference(ForegroundProperty, "AccentTextBrush");
        }
        b.Click += (_, _) => Safe(click);
        panel.Children.Add(b);
        return b;
    }

    void Safe(Action action) {
        try { if (!busy) action(); } catch (Exception e) { Error(e); }
    }

    void Error(Exception e) => MessageBox.Show(this, e.Message, "VHD Explorer", MessageBoxButton.OK, MessageBoxImage.Warning);

    async void Job(string title, Action task, Action done = null) {
        if (busy) return;
        busy = true; work.IsEnabled = false; message.Text = title; Mouse.OverrideCursor = Cursors.Wait;
        Exception failure = null;
        try { await Task.Run(task); } catch (Exception e) { failure = e; }
        finally { busy = false; work.IsEnabled = true; Mouse.OverrideCursor = null; message.Text = source; }
        if (failure != null) Error(failure);
        if (failure == null) Safe(() => done?.Invoke());
        else if (mounted) Safe(Reload);
    }

    string Ask(string title, string value = "") {
        var box = new TextBox { Text = value, MinWidth = 360, Margin = new Thickness(0, 10, 0, 14) };
        var p = new StackPanel { Margin = new Thickness(20) };
        var w = new Window {
            Title = title, Owner = this, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            SizeToContent = SizeToContent.WidthAndHeight, Content = p, ResizeMode = ResizeMode.NoResize
        };
        ThemeDialog(w);
        p.Children.Add(Text(title, 15, true));
        p.Children.Add(box);
        var actions = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        Btn(actions, "Cancel", () => w.DialogResult = false);
        var ok = Btn(actions, "Confirm", () => w.DialogResult = true, null, true);
        ok.IsDefault = true;
        p.Children.Add(actions);
        w.Loaded += (_, _) => { box.Focus(); box.SelectAll(); };
        return w.ShowDialog() == true ? box.Text : null;
    }

    bool Confirm(string text) => MessageBox.Show(this, text, "VHD Explorer", MessageBoxButton.YesNo,
        MessageBoxImage.Warning, MessageBoxResult.No) == MessageBoxResult.Yes;

    public Explorer() {
        Title = "VHD Explorer";
        Width = 1360; Height = 820; MinWidth = 940; MinHeight = 600;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;
        FontFamily = new("Segoe UI Variable Text, Segoe UI");
        FontSize = 13;
        WindowStyle = WindowStyle.None;
        ResizeMode = ResizeMode.CanResize;
        WindowChrome.SetWindowChrome(this, new WindowChrome {
            CaptionHeight = 42,
            CornerRadius = new CornerRadius(10),
            GlassFrameThickness = new Thickness(0),
            ResizeBorderThickness = new Thickness(6),
            UseAeroCaptionButtons = false
        });

        ApplyThemeResources();
        Content = root;
        root.SetResourceReference(Panel.BackgroundProperty, "ShellBrush");

        Closing += (_, e) => {
            if (busy) { e.Cancel = true; return; }
            if (mounted && !closing) {
                e.Cancel = true; SaveSettings();
                Job("Flushing image", () => Disk.Call("close"), () => { closing = true; Close(); });
            }
        };
        PreviewKeyDown += Keys;
        HookMaximizeWorkArea();
        StateChanged += (_, _) => UpdateMaxButton();
        BuildTitlebar();
        Place(root, titlebar, Dock.Top);
        root.Children.Add(work);
        Home();
    }

    void BuildTitlebar() {
        titlebar.Children.Clear();
        titlebar.Height = 44;
        titlebar.Margin = new Thickness(10, 4, 8, 2);

        // Left navigation cluster (mirrors Arke's sidebar-aligned titlebar controls)
        var leftBar = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center, Width = 226 };
        var brand = new Border {
            Width = 24, Height = 24, CornerRadius = new CornerRadius(6),
            Margin = new Thickness(4, 0, 10, 0),
            Background = BrushOf(Pal.Accent),
            Child = MakeIcon(VectorIcons.Folder, 13, "#FFFFFF", 1.8)
        };
        leftBar.Children.Add(brand);

        var navBtns = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        IconBtn(navBtns, VectorIcons.Back, () => { if (mounted) History(active, true); }, "Back");
        IconBtn(navBtns, VectorIcons.Forward, () => { if (mounted) History(active, false); }, "Forward");
        IconBtn(navBtns, VectorIcons.Refresh, () => { if (mounted) Load(active); }, "Refresh (F5)");
        IconBtn(navBtns, VectorIcons.Edit, () => { if (mounted) Address(); }, "Edit path (Ctrl+L)");
        WindowChrome.SetIsHitTestVisibleInChrome(navBtns, true);
        leftBar.Children.Add(navBtns);

        var toggleSide = IconBtn(leftBar, VectorIcons.Sidebar, () => {
            sidebarVisible = !sidebarVisible;
            sidebarWrap.Visibility = sidebarVisible ? Visibility.Visible : Visibility.Collapsed;
        }, "Toggle sidebar");
        toggleSide.Margin = new Thickness(18, 0, 0, 0);
        WindowChrome.SetIsHitTestVisibleInChrome(toggleSide, true);
        Place(titlebar, leftBar, Dock.Left);

        // Right window caption buttons
        var winBtns = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        var minBtn = IconBtn(winBtns, VectorIcons.Min, () => WindowState = WindowState.Minimized, "Minimize", iconSize: 11);
        maxBtn = IconBtn(winBtns, VectorIcons.Max, () => WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized, "Maximize", iconSize: 11);
        var closeBtn = IconBtn(winBtns, VectorIcons.Close, Close, "Close", iconSize: 11);
        minBtn.Padding = maxBtn.Padding = closeBtn.Padding = new Thickness(11, 8, 11, 8);
        UpdateMaxButton();
        WindowChrome.SetIsHitTestVisibleInChrome(winBtns, true);
        Place(titlebar, winBtns, Dock.Right);

        // Centered Arke Search Pill
        var searchPill = new Border {
            Width = 380, Height = 30, CornerRadius = new CornerRadius(8),
            VerticalAlignment = VerticalAlignment.Center,
            HorizontalAlignment = HorizontalAlignment.Center,
            BorderThickness = new Thickness(1)
        };
        searchPill.SetResourceReference(Border.BackgroundProperty, "SearchBrush");
        searchPill.SetResourceReference(Border.BorderBrushProperty, "CardBorderBrush");
        WindowChrome.SetIsHitTestVisibleInChrome(searchPill, true);

        var searchGrid = new Grid { Margin = new Thickness(10, 0, 10, 0) };
        searchGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        searchGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

        var sIcon = MakeIcon(VectorIcons.Search, 13);
        sIcon.Margin = new Thickness(0, 0, 8, 0);
        sIcon.VerticalAlignment = VerticalAlignment.Center;
        searchGrid.Children.Add(sIcon);

        searchPlaceholder = Text("Search folder (Ctrl+F)", 12.5, false, "InkSubtleBrush");
        searchPlaceholder.VerticalAlignment = VerticalAlignment.Center;
        searchPlaceholder.IsHitTestVisible = false;
        Grid.SetColumn(searchPlaceholder, 1);
        searchGrid.Children.Add(searchPlaceholder);

        titleSearch = new TextBox {
            Background = Brushes.Transparent,
            BorderThickness = new Thickness(0),
            Padding = new Thickness(0),
            FontSize = 12.5,
            VerticalContentAlignment = VerticalAlignment.Center
        };
        titleSearch.SetResourceReference(ForegroundProperty, "InkBrush");
        titleSearch.SetResourceReference(TextBox.CaretBrushProperty, "InkBrush");
        titleSearch.TextChanged += (_, _) => {
            searchPlaceholder.Visibility = string.IsNullOrEmpty(titleSearch.Text) ? Visibility.Visible : Visibility.Collapsed;
            if (syncingSearch || !mounted || active == null) return;
            active.T.Query = titleSearch.Text;
            Filter(active);
        };
        Grid.SetColumn(titleSearch, 1);
        searchGrid.Children.Add(titleSearch);
        searchPill.Child = searchGrid;
        titlebar.Children.Add(searchPill);
    }

    void UpdateMaxButton() {
        if (maxBtn == null) return;
        bool maxed = WindowState == WindowState.Maximized;
        maxBtn.Content = MakeIcon(maxed ? VectorIcons.Restore : VectorIcons.Max, 11);
        maxBtn.ToolTip = maxed ? "Restore" : "Maximize";
    }

    void ToggleTheme() {
        darkTheme = !darkTheme;
        ApplyThemeResources();
        BuildTitlebar();
        if (mounted) {
            Render(left);
            if (split) Render(right);
            Sidebar();
            Inspect();
        } else {
            Home();
        }
        SaveSettings();
    }

    void Home() {
        mounted = false; source = "";
        searchPlaceholder.Text = "Open an image or AOW rootfs to begin";
        sidebarWrap.Child = null; inspectorWrap.Child = null; mainCard.Child = null;
        work.Children.Clear();

        var card = new Border {
            Width = 520, CornerRadius = new CornerRadius(14), Padding = new Thickness(32),
            BorderThickness = new Thickness(1), VerticalAlignment = VerticalAlignment.Center, HorizontalAlignment = HorizontalAlignment.Center
        };
        card.SetResourceReference(Border.BackgroundProperty, "CardBrush");
        card.SetResourceReference(Border.BorderBrushProperty, "CardBorderBrush");

        var stack = new StackPanel();
        var topRow = new DockPanel { Margin = new Thickness(0, 0, 0, 12), LastChildFill = false };
        var badge = Text("VHD EXPLORER", 11, true, "AccentBrush");
        badge.VerticalAlignment = VerticalAlignment.Center;
        Place(topRow, badge, Dock.Left);
        var themeBtn = IconBtn(topRow, VectorIcons.Theme, ToggleTheme, "Switch Light / Dark theme");
        DockPanel.SetDock(themeBtn, Dock.Right);
        stack.Children.Add(topRow);

        var title = Text("Browse a Linux filesystem", 26, true);
        title.Margin = new Thickness(0, 0, 0, 8);
        stack.Children.Add(title);

        var sub = Text("Open a VHD/VHDX/VDI/raw disk image or a GameLoop AOW rootfs folder. Changes are written directly to the mounted filesystem.", 13.5, false, "InkMutedBrush");
        sub.Margin = new Thickness(0, 0, 0, 22);
        stack.Children.Add(sub);

        var b1 = Btn(stack, "Open disk image…", () => {
            var d = new OpenFileDialog { Filter = "Disk images|*.vhd;*.vhdx;*.vdi;*.img;*.bin|All files|*.*" };
            if (d.ShowDialog() == true) Open(d.FileName);
        }, null, true, VectorIcons.Drive);
        b1.Padding = new Thickness(14, 10, 14, 10); b1.Margin = new Thickness(0, 0, 0, 8);

        var b2 = Btn(stack, "Choose AOW root folder…", () => {
            var d = new OpenFolderDialog();
            if (d.ShowDialog() == true) Open(d.FolderName);
        }, null, false, VectorIcons.Folder);
        b2.Padding = new Thickness(14, 10, 14, 10); b2.Margin = new Thickness(0, 0, 0, 6);

        var b3 = Btn(stack, "Detect GameLoop installation", () => Open(Disk.Call("detect")), null, false, VectorIcons.Search);
        b3.Padding = new Thickness(14, 10, 14, 10);

        card.Child = stack;
        work.Children.Add(card);
    }

    void Open(string path) {
        if (string.IsNullOrEmpty(path)) throw new IOException("No installation found.");
        Job("Mounting " + path, () => Disk.Call("open", path), Start);
    }

    void Start() {
        mounted = true;
        source = Disk.Call("describe");
        message.Text = source;
        pins.Clear(); tags.Clear(); shelf.Clear(); clip.Clear(); spaces.Clear(); undo.Clear(); redo.Clear();
        places = new(); info = new(); tools = new() { Orientation = Orientation.Horizontal };
        tabList = new() { Orientation = Orientation.Horizontal }; grid = new();
        left = new(); right = new(); active = left; split = false;
        work.Children.Clear();

        // Left Sidebar
        sidebarWrap = new Border { Width = 236, Margin = new Thickness(8, 0, 8, 8) };
        sidebarWrap.Visibility = sidebarVisible ? Visibility.Visible : Visibility.Collapsed;
        var sideDock = new DockPanel();

        // Bottom Sidebar Dock (Settings, Theme, Compare, Find | Unmount)
        var bottomDock = new DockPanel { Margin = new Thickness(4, 6, 4, 2) };
        var dockLeft = new StackPanel { Orientation = Orientation.Horizontal };
        IconBtn(dockLeft, VectorIcons.Settings, Customize, "Customize toolbar…", iconSize: 14);
        IconBtn(dockLeft, VectorIcons.Theme, ToggleTheme, "Switch Light / Dark theme", iconSize: 14);
        IconBtn(dockLeft, VectorIcons.Compare, Compare, "Compare panes", iconSize: 14);
        IconBtn(dockLeft, VectorIcons.Search, Find, "Find below", iconSize: 14);
        Place(bottomDock, dockLeft, Dock.Left);

        var dockRight = new StackPanel { Orientation = Orientation.Horizontal };
        IconBtn(dockRight, VectorIcons.Eject, () => { SaveSettings(); Job("Saving changes", () => Disk.Call("close"), Home); }, "Unmount", iconSize: 14);
        Place(bottomDock, dockRight, Dock.Right);
        Place(sideDock, bottomDock, Dock.Bottom);

        sideDock.Children.Add(Scroll(places));
        sidebarWrap.Child = sideDock;
        Place(work, sidebarWrap, Dock.Left);

        // Right area: Tab Strip (on shell) + Main Rounded Card
        var rightArea = new DockPanel { Margin = new Thickness(0, 0, 8, 8) };

        // Top Horizontal Tab Strip (above mainCard, matching Arke)
        var tabDock = new DockPanel { Margin = new Thickness(2, 0, 2, 6) };
        var inspBtn = IconBtn(tabDock, VectorIcons.Inspector, () => {
            inspector = !inspector;
            inspectorWrap.Visibility = inspector ? Visibility.Visible : Visibility.Collapsed;
        }, "Toggle inspector", "Inspector");
        DockPanel.SetDock(inspBtn, Dock.Right);

        var tabRow = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        tabRow.Children.Add(tabList);
        IconBtn(tabRow, VectorIcons.Plus, () => NewTab(active.T.Path), "New tab (Ctrl+T)", iconSize: 13);
        tabDock.Children.Add(tabRow);
        Place(rightArea, tabDock, Dock.Top);

        // Main Rounded Card (Toolbar + File Area + Inspector + Status)
        mainCard = new Border {
            CornerRadius = new CornerRadius(10),
            BorderThickness = new Thickness(1),
            ClipToBounds = true
        };
        mainCard.SetResourceReference(Border.BackgroundProperty, "CardBrush");
        mainCard.SetResourceReference(Border.BorderBrushProperty, "CardBorderBrush");

        var cardDock = new DockPanel();

        // Top Card Bar: Up + Breadcrumbs on Left, Icon Action Toolbar on Right
        var topBar = new Border { BorderThickness = new Thickness(0, 0, 0, 1), Padding = new Thickness(10, 6, 10, 6) };
        topBar.SetResourceReference(Border.BorderBrushProperty, "DividerBrush");
        var topDock = new DockPanel();

        void AddToolSep() {
            var sep = new Border { Width = 1, Height = 16, Margin = new Thickness(5, 0, 5, 0), VerticalAlignment = VerticalAlignment.Center };
            sep.SetResourceReference(Border.BackgroundProperty, "DividerBrush");
            tools.Children.Add(sep);
        }

        tools.Children.Clear();
        IconBtn(tools, VectorIcons.Plus, () => Menu(("New folder", () => Create(true)), ("New file", () => Create(false))), "New", "New");
        IconBtn(tools, VectorIcons.Import, () => Menu(("Import files…", () => Import(false)), ("Import folder…", () => Import(true))), "Import", "Import");
        IconBtn(tools, VectorIcons.Export, Export, "Export to Windows", "Export");
        AddToolSep();
        IconBtn(tools, VectorIcons.Cut, () => Collect(true), "Cut (Ctrl+X)", "Cut");
        IconBtn(tools, VectorIcons.Copy, () => Collect(false), "Copy (Ctrl+C)", "Copy");
        IconBtn(tools, VectorIcons.Paste, () => Paste(clip, cut), "Paste (Ctrl+V)", "Paste");
        IconBtn(tools, VectorIcons.Undo, () => Reverse(undo, redo), "Undo (Ctrl+Z)", "Undo");
        IconBtn(tools, VectorIcons.Redo, () => Reverse(redo, undo), "Redo (Ctrl+Y)", "Redo");
        AddToolSep();
        IconBtn(tools, VectorIcons.Sort, () => Menu(("Name", () => Sort(active, "Name")), ("Size", () => Sort(active, "Size")), ("Type", () => Sort(active, "Type")), ("Mode", () => Sort(active, "Mode"))), "Sort", "Sort");
        IconBtn(tools, VectorIcons.View, () => Menu(("Details", () => View("Details")), ("List", () => View("List")), ("Icons", () => View("Icons")), ("Toggle hidden files", () => { hidden = !hidden; Reload(); })), "View", "View");
        IconBtn(tools, VectorIcons.Split, ToggleSplit, "Split pane (F6)", "Split");
        Place(topDock, tools, Dock.Right);

        var crumbBar = new DockPanel { Margin = new Thickness(0, 0, 12, 0) };
        var upBtn = IconBtn(crumbBar, VectorIcons.Up, () => Go(ParentPath(active.T.Path)), "Up one folder");
        DockPanel.SetDock(upBtn, Dock.Left);

        crumbPill = new Border {
            CornerRadius = new CornerRadius(7), BorderThickness = new Thickness(1),
            Padding = new Thickness(6, 2, 6, 2), Margin = new Thickness(4, 0, 0, 0),
            ClipToBounds = true
        };
        crumbPill.SetResourceReference(Border.BackgroundProperty, "SurfaceBrush");
        crumbPill.SetResourceReference(Border.BorderBrushProperty, "DividerBrush");
        crumbPill.SizeChanged += (_, _) => { if (mounted && active != null) RenderCrumbs(active); };
        var crumbInner = new DockPanel();
        var dropBtn = IconBtn(crumbInner, VectorIcons.ChevronDown, Address, "Edit path (Ctrl+L)", iconSize: 12);
        dropBtn.Padding = new Thickness(6, 4, 6, 4);
        DockPanel.SetDock(dropBtn, Dock.Right);
        crumbInner.Children.Add(left.Crumbs);
        crumbPill.Child = crumbInner;
        crumbBar.Children.Add(crumbPill);
        topDock.Children.Add(crumbBar);

        topBar.Child = topDock;
        Place(cardDock, topBar, Dock.Top);

        // Bottom Status Bar inside Main Card
        var statusBar = new Border { BorderThickness = new Thickness(0, 1, 0, 0), Padding = new Thickness(14, 6, 14, 6) };
        statusBar.SetResourceReference(Border.BorderBrushProperty, "DividerBrush");
        var statusDock = new DockPanel();
        message = Text(source, 11.5, false, "InkSubtleBrush");
        message.HorizontalAlignment = HorizontalAlignment.Right;
        Place(statusDock, message, Dock.Right);
        statusDock.Children.Add(left.Status);
        statusBar.Child = statusDock;
        Place(cardDock, statusBar, Dock.Bottom);

        // Right Inspector Panel inside Main Card
        inspectorWrap = new Border {
            Width = 268, BorderThickness = new Thickness(1, 0, 0, 0),
            Visibility = inspector ? Visibility.Visible : Visibility.Collapsed
        };
        inspectorWrap.SetResourceReference(Border.BorderBrushProperty, "DividerBrush");
        inspectorWrap.Child = Scroll(info);
        Place(cardDock, inspectorWrap, Dock.Right);

        cardDock.Children.Add(grid);
        mainCard.Child = cardDock;
        rightArea.Children.Add(mainCard);
        work.Children.Add(rightArea);

        ReadSettings();
        Restore(left.T); Restore(right.T);
        Setup(left); Setup(right);
        LayoutPanes();
        Sidebar();
        Reload();
    }

    void Sidebar() {
        places.Children.Clear();
        Btn(places, "Root  /", () => Go("/"), null, false, VectorIcons.Home);

        // Favorites section
        var favHdr = Text("Favorites", 11.5, true, "InkSubtleBrush");
        favHdr.Margin = new Thickness(10, 12, 10, 4);
        places.Children.Add(favHdr);
        Btn(places, "Pin this folder", () => { if (!pins.Contains(active.T.Path)) pins.Add(active.T.Path); Sidebar(); }, null, false, VectorIcons.Pin);
        foreach (var s in pins) {
            var b = Btn(places, s == "/" ? "/" : System.IO.Path.GetFileName(s), () => Go(s), s, false, VectorIcons.Folder);
            b.MouseRightButtonUp += (_, _) => { pins.Remove(s); Sidebar(); };
        }

        // Workspaces / Partitions Card
        var card = new Border {
            CornerRadius = new CornerRadius(10), Padding = new Thickness(6), Margin = new Thickness(4, 10, 4, 4)
        };
        card.SetResourceReference(Border.BackgroundProperty, "SurfaceBrush");
        var cardStack = new StackPanel();
        var partBtn = Btn(cardStack, "Partitions", () => {
            List<(string, Action)> entries = new();
            Disk.Call("parts", emit: (_, current, size, i, u, g) => entries.Add(($"{(current == 1 ? "✓ " : "")}Partition {i}  ·  {Entry.Format(size)}", () => {
                if (current == 0 && Confirm("Switch partitions and reset the workspace?")) {
                    SaveSettings(); Job("Mounting partition", () => Disk.Call("mount", n: i), Start);
                }
            })));
            Menu(entries.ToArray());
        }, "Switch ext4 partition", false, VectorIcons.Drive);
        Btn(cardStack, "Save tabs as group…", () => {
            var name = Ask("Name this tab group");
            if (!string.IsNullOrWhiteSpace(name)) { spaces[name] = active.Tabs.Select(t => t.Path).ToArray(); Sidebar(); }
        }, null, false, VectorIcons.Plus);
        foreach (var pair in spaces) {
            Btn(cardStack, pair.Key, () => {
                active.Tabs = pair.Value.Select(s => new Tab { Path = s }).ToList();
                Switch(active, active.Tabs[0]);
            }, null, false, VectorIcons.Folder);
        }
        card.Child = cardStack;
        places.Children.Add(card);

        // Tags
        var distinctTags = tags.Values.Distinct().ToList();
        if (distinctTags.Count > 0) {
            var tagHdr = Text("Tags", 11.5, true, "InkSubtleBrush");
            tagHdr.Margin = new Thickness(10, 10, 10, 4);
            places.Children.Add(tagHdr);
            foreach (var tag in distinctTags)
                Btn(places, tag, () => { titleSearch.Text = tag; }, null, false, VectorIcons.Tag);
        }

        // Shelf
        var shelfHdr = Text($"Shelf  ({shelf.Count})", 11.5, true, "InkSubtleBrush");
        shelfHdr.Margin = new Thickness(10, 10, 10, 4);
        places.Children.Add(shelfHdr);
        if (shelf.Count > 0) {
            Btn(places, "Copy shelf here", () => Paste(shelf, false), null, false, VectorIcons.Paste);
            Btn(places, "Clear shelf", () => { shelf.Clear(); Sidebar(); }, null, false, VectorIcons.Trash);
            foreach (var s in shelf) {
                var b = Btn(places, System.IO.Path.GetFileName(s), () => Go(ParentPath(s)), s, false, VectorIcons.Shelf);
                b.MouseRightButtonUp += (_, _) => { shelf.Remove(s); Sidebar(); };
            }
        }

        RenderTabs();
    }

    void RenderTabs() {
        tabList.Children.Clear();
        if (active == null) return;
        foreach (var tab in active.Tabs) {
            bool isCurrent = active.T == tab;
            var pill = new Border {
                CornerRadius = new CornerRadius(7), Margin = new Thickness(0, 0, 4, 0),
                Padding = new Thickness(10, 5, 8, 5), Cursor = Cursors.Hand,
                BorderThickness = new Thickness(1)
            };
            if (isCurrent) {
                pill.SetResourceReference(Border.BackgroundProperty, "CardBrush");
                pill.SetResourceReference(Border.BorderBrushProperty, "CardBorderBrush");
            } else {
                pill.BorderBrush = Brushes.Transparent;
            }

            var row = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            var icon = MakeIcon(VectorIcons.Folder, 13, isCurrent ? Pal.Accent : null);
            icon.Margin = new Thickness(0, 0, 6, 0);
            row.Children.Add(icon);

            var label = Text(tab.Path == "/" ? "Root" : System.IO.Path.GetFileName(tab.Path), 12.5, isCurrent);
            label.MaxWidth = 150;
            label.VerticalAlignment = VerticalAlignment.Center;
            row.Children.Add(label);

            if (active.Tabs.Count > 1) {
                var close = new Button {
                    Content = MakeIcon(VectorIcons.Close, 9),
                    Padding = new Thickness(3), Margin = new Thickness(6, 0, 0, 0),
                    ToolTip = "Close tab"
                };
                close.Click += (_, e) => { e.Handled = true; Safe(() => CloseTab(active, tab)); };
                row.Children.Add(close);
            }

            pill.Child = row;
            pill.ToolTip = tab.Path;
            pill.MouseLeftButtonUp += (_, _) => Safe(() => Switch(active, tab));
            tabList.Children.Add(pill);
        }
    }

    static string ParentPath(string path) => path.LastIndexOf('/') <= 0 ? "/" : path[..path.LastIndexOf('/')];

    void LayoutPanes() {
        grid.Children.Clear(); grid.ColumnDefinitions.Clear();
        grid.ColumnDefinitions.Add(new()); grid.Children.Add(left.Body);
        if (split) {
            grid.ColumnDefinitions.Add(new() { Width = new(1) }); grid.ColumnDefinitions.Add(new());
            var bar = new GridSplitter { Width = 1, HorizontalAlignment = HorizontalAlignment.Stretch };
            bar.SetResourceReference(Panel.BackgroundProperty, "DividerBrush");
            Grid.SetColumn(bar, 1); grid.Children.Add(bar); Grid.SetColumn(right.Body, 2); grid.Children.Add(right.Body);
        }
    }

    void ToggleSplit() {
        split = !split; LayoutPanes();
        if (!split) Activate(left);
        else { if (right.T.Rows.Count == 0) right.T.Path = left.T.Path; Load(right); }
    }

    void Activate(Pane p) {
        active = p;
        SyncSearchBox(p);
        RenderCrumbs(p);
        RenderTabs();
        Inspect();
    }

    void SyncSearchBox(Pane p) {
        syncingSearch = true;
        titleSearch.Text = p.T.Query ?? "";
        var folderName = p.T.Path == "/" ? "Root" : System.IO.Path.GetFileName(p.T.Path);
        searchPlaceholder.Text = $"Search {folderName} (Ctrl+F)";
        searchPlaceholder.Visibility = string.IsNullOrEmpty(titleSearch.Text) ? Visibility.Visible : Visibility.Collapsed;
        syncingSearch = false;
    }

    void Setup(Pane p) {
        var body = p.Body;
        body.PreviewMouseDown += (_, _) => { if (active != p) Activate(p); };
        body.GotKeyboardFocus += (_, _) => { if (active != p) Activate(p); };

        p.Status.FontSize = 11.5;
        p.Status.SetResourceReference(TextBlock.ForegroundProperty, "InkMutedBrush");
        p.Status.VerticalAlignment = VerticalAlignment.Center;
        body.Children.Add(p.Files);

        var f = p.Files;
        f.SelectionChanged += (_, _) => { Count(p); if (active == p) Inspect(); };
        Point start = default;
        bool canDrag = false;
        f.PreviewMouseLeftButtonDown += (_, e) => { start = e.GetPosition(f); canDrag = e.ClickCount == 1; };
        f.PreviewMouseLeftButtonUp += (_, _) => canDrag = false;
        f.MouseDoubleClick += (_, e) => { canDrag = false; if (Item(p, e.OriginalSource) != null) Safe(OpenItem); };
        f.PreviewMouseRightButtonDown += (_, e) => {
            var item = Item(p, e.OriginalSource);
            if (item == null) f.UnselectAll();
            else if (!item.IsSelected) f.SelectedItem = item.Content;
            e.Handled = true;
        };
        f.MouseRightButtonUp += (_, e) => { Activate(p); Safe(Context); e.Handled = true; };
        f.MouseMove += (_, e) => {
            if (canDrag && e.LeftButton == MouseButtonState.Pressed && (e.GetPosition(f) - start).Length > 14 && p.Pick.Length > 0 && Item(p, e.OriginalSource) != null) {
                canDrag = false;
                DragDrop.DoDragDrop(f, new DataObject("LinuxPaths", p.Pick.Select(x => x.Full).ToArray()), DragDropEffects.Copy);
            }
        };
        f.Drop += (_, e) => Safe(() => {
            Activate(p);
            var target = Item(p, e.OriginalSource)?.Content as Entry;
            string dest = target?.Dir == true ? target.Full : p.T.Path;
            if (e.Data.GetData("LinuxPaths") is string[] paths) {
                var valid = paths.Where(src => dest != src && !dest.StartsWith(src + "/", StringComparison.Ordinal) && dest != ParentPath(src)).ToArray();
                if (valid.Length > 0) Paste(valid, false, dest);
            }
            else if (e.Data.GetData(DataFormats.FileDrop) is string[] hosts) ImportPaths(hosts, dest);
        });
    }

    static ListViewItem Item(Pane p, object source) => source is DependencyObject o ? ItemsControl.ContainerFromElement(p.Files, o) as ListViewItem : null;
    void Address() { var path = Ask("Linux path", active.T.Path); if (path != null) Go(path); }

    void Switch(Pane p, Tab tab) {
        p.T = tab;
        Activate(p);
        Load(p);
    }

    void NewTab(string path) {
        var t = new Tab { Path = path };
        Restore(t); active.Tabs.Add(t); Switch(active, t);
    }

    void CloseTab(Pane p, Tab tab) {
        if (p.Tabs.Count == 1) return;
        p.Tabs.Remove(tab);
        Switch(p, tab == p.T ? p.Tabs.Last() : p.T);
    }

    void History(Pane p, bool back) {
        var from = back ? p.T.Back : p.T.Next; var to = back ? p.T.Next : p.T.Back;
        if (from.Count == 0) return;
        var path = from.Peek(); var rows = Disk.List(path);
        from.Pop(); to.Push(p.T.Path); Display(p, path, rows);
    }

    void Go(string path) {
        if (!path.StartsWith('/')) throw new IOException("Use an absolute Linux path.");
        string normalized = "/";
        foreach (var part in path.Split('/', StringSplitOptions.RemoveEmptyEntries))
            if (part != ".") normalized = part == ".." ? ParentPath(normalized) : Disk.Join(normalized, part);
        var rows = Disk.List(normalized);
        var t = active.T;
        if (normalized != t.Path) { t.Back.Push(t.Path); t.Next.Clear(); }
        Display(active, normalized, rows);
    }

    void Display(Pane p, string path, List<Entry> rows) {
        p.T.Path = path; Restore(p.T); p.T.Rows = rows; p.T.Query = "";
        SyncSearchBox(p);
        Render(p);
        RenderTabs();
    }

    void Reload() { Load(left); if (split) Load(right); Activate(active); }
    void Load(Pane p) {
        try { p.T.Rows = Disk.List(p.T.Path); }
        catch { p.T.Rows.Clear(); Render(p); throw; }
        Render(p);
    }

    void RenderCrumbs(Pane p) {
        var bar = left.Crumbs;
        bar.Children.Clear();

        var segs = new List<(string Label, string Dest)> { ("/", "/") };
        string acc = "/";
        foreach (var part in p.T.Path.Split('/', StringSplitOptions.RemoveEmptyEntries)) {
            acc = Disk.Join(acc, part);
            segs.Add((part, acc));
        }

        double EstWidth(string s) => Math.Max(22, s.Length * 7.2 + 20) + 14;
        double avail = crumbPill.ActualWidth > 80 ? crumbPill.ActualWidth - 48 : 480;

        void AddChev() {
            var chev = MakeIcon(VectorIcons.ChevronRight, 11);
            chev.VerticalAlignment = VerticalAlignment.Center;
            chev.Margin = new Thickness(1, 0, 1, 0);
            bar.Children.Add(chev);
        }

        void AddSeg(string label, string dest, double maxW = 220) {
            var b = Btn(bar, label, () => Go(dest), dest);
            b.Padding = new Thickness(7, 3, 7, 3);
            b.MaxWidth = maxW;
        }

        double total = segs.Sum(s => EstWidth(s.Label));
        if (total <= avail || segs.Count <= 2) {
            for (int i = 0; i < segs.Count; i++) {
                if (i > 0) AddChev();
                AddSeg(segs[i].Label, segs[i].Dest, i == segs.Count - 1 ? Math.Max(120, avail - 40) : 220);
            }
            return;
        }

        // Collapse middle segments into "..." (matching Arke)
        double used = EstWidth("/") + EstWidth("...");
        int startIdx = segs.Count - 1;
        used += EstWidth(segs[startIdx].Label);
        while (startIdx > 1 && used + EstWidth(segs[startIdx - 1].Label) <= avail) {
            startIdx--;
            used += EstWidth(segs[startIdx].Label);
        }

        AddSeg("/", "/");
        if (startIdx > 1) {
            AddChev();
            var hiddenSegs = segs.GetRange(1, startIdx - 1);
            var ell = Btn(bar, "...", () => Menu(hiddenSegs.Select(s => (s.Label, (Action)(() => Go(s.Dest)))).ToArray()), "Collapsed folders");
            ell.Padding = new Thickness(7, 3, 7, 3);
        }
        for (int i = startIdx; i < segs.Count; i++) {
            AddChev();
            AddSeg(segs[i].Label, segs[i].Dest, i == segs.Count - 1 ? Math.Max(120, avail - 80) : 200);
        }
    }

    void Render(Pane p) {
        if (p == active) RenderCrumbs(p);
        var f = p.Files;
        f.View = null; f.ItemTemplate = null; f.ItemContainerStyle = null;
        bool icons = p.T.View == "Icons";
        string panel = icons ? "<WrapPanel/>" : "<VirtualizingStackPanel/>";
        f.ItemsPanel = (ItemsPanelTemplate)XamlReader.Parse($"<ItemsPanelTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'>{panel}</ItemsPanelTemplate>");
        ScrollViewer.SetHorizontalScrollBarVisibility(f, icons ? ScrollBarVisibility.Disabled : ScrollBarVisibility.Auto);

        var nameTemplate = (DataTemplate)XamlReader.Parse("""
<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
 <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
  <Image Source="{Binding Artwork}" Width="18" Height="18" Margin="2,3,10,3"/>
  <TextBlock VerticalAlignment="Center" Text="{Binding Name}" TextTrimming="CharacterEllipsis" ToolTip="{Binding Full}"/>
  <Border Width="7" Height="11" CornerRadius="2" Margin="8,0,0,0" VerticalAlignment="Center" Background="{Binding LabelBrush}" Visibility="{Binding HasLabel}"/>
 </StackPanel>
</DataTemplate>
""".Replace("Orientation=\"Horizontal\" VerticalAlignment=\"Center\"", icons ? "Width=\"104\" Height=\"84\"" : "Orientation=\"Horizontal\" VerticalAlignment=\"Center\"")
   .Replace("Width=\"18\" Height=\"18\"", icons ? "Width=\"44\" Height=\"44\"" : "Width=\"18\" Height=\"18\""));

        if (p.T.View == "Details") {
            f.ItemContainerStyle = BuildListItemStyle(true);
            var view = new GridView();
            foreach (var (name, width) in new[] { ("Name", 290), ("Size", 90), ("Type", 96), ("Mode", 74), ("Owner", 96) }) {
                string arrow = p.T.Sort == name ? (p.T.Desc ? "  ↓" : "  ↑") : "";
                var header = new GridViewColumnHeader { Content = (name == "Owner" ? "UID : GID" : name) + arrow };
                header.Click += (_, _) => Sort(p, name);
                var col = new GridViewColumn { Header = header, Width = width };
                if (name == "Name") col.CellTemplate = nameTemplate;
                else col.DisplayMemberBinding = new Binding(name);
                view.Columns.Add(col);
            }
            f.View = view;
        } else {
            f.ItemContainerStyle = BuildListItemStyle(false);
            f.ItemTemplate = nameTemplate;
        }
        Filter(p);
    }

    void View(string v) { active.T.View = v; Remember(active); Render(active); }
    void Sort(Pane p, string key) { p.T.Desc = p.T.Sort == key && !p.T.Desc; p.T.Sort = key; Remember(p); Render(p); }

    void Filter(Pane p) {
        var t = p.T;
        foreach (var e in t.Rows) e.Label = tags.GetValueOrDefault(e.Full, "");
        var rows = t.Rows.Where(e => (hidden || !e.Name.StartsWith('.')) &&
            (e.Full + " " + e.Label + " " + e.Type).Contains(t.Query, StringComparison.OrdinalIgnoreCase));
        object KeyOf(Entry e) => t.Sort switch { "Size" => e.Bytes, "Type" => e.Type, "Mode" => e.Bits, "Owner" => e.Uid, _ => e.Name };
        var groups = rows.OrderByDescending(e => e.Dir);
        p.Files.ItemsSource = (t.Desc ? groups.ThenByDescending(KeyOf) : groups.ThenBy(KeyOf)).ToArray();
        Count(p);
    }

    void Count(Pane p) {
        var sel = p.Pick;
        string selInfo = sel.Length == 1 && !sel[0].Dir ? $"   ·   1 selected   ·   {sel[0].Size}" : $"   ·   {sel.Length} selected";
        left.Status.Text = $"{p.Files.Items.Count} items{selInfo}   ·   {p.T.Sort} {(p.T.Desc ? "↓" : "↑")}";
    }

    void Inspect() {
        info.Children.Clear();
        info.Margin = new Thickness(16);

        var picked = active.Pick;
        if (picked.Length != 1) {
            var emptyCard = new Border {
                Height = 140, CornerRadius = new CornerRadius(10), Margin = new Thickness(0, 0, 0, 14),
                Child = MakeIcon(VectorIcons.Folder, 44)
            };
            emptyCard.SetResourceReference(Border.BackgroundProperty, "PreviewBrush");
            info.Children.Add(emptyCard);
            var h = Text(active.T.Path == "/" ? "Root" : System.IO.Path.GetFileName(active.T.Path), 15, true);
            h.Margin = new Thickness(0, 0, 0, 4);
            info.Children.Add(h);
            info.Children.Add(Text($"{active.Files.Items.Count} items  ·  {picked.Length} selected", 12.5, false, "InkMutedBrush"));
            var hint = Text("Select an item to inspect metadata, or press Space for Quick Look.", 12, false, "InkSubtleBrush");
            hint.Margin = new Thickness(0, 12, 0, 0);
            info.Children.Add(hint);
            return;
        }

        var e = picked[0];
        var previewCard = new Border {
            Height = 152, CornerRadius = new CornerRadius(10), Margin = new Thickness(0, 0, 0, 14),
            Child = new Image { Source = e.Artwork, Width = 76, Height = 76, VerticalAlignment = VerticalAlignment.Center, HorizontalAlignment = HorizontalAlignment.Center }
        };
        previewCard.SetResourceReference(Border.BackgroundProperty, "PreviewBrush");
        info.Children.Add(previewCard);

        var titleRow = new DockPanel { Margin = new Thickness(0, 0, 0, 12) };
        var openQuick = IconBtn(titleRow, VectorIcons.Eye, OpenItem, e.Dir ? "Open folder" : "Quick Look (Space)", iconSize: 14);
        DockPanel.SetDock(openQuick, Dock.Right);
        var nameTxt = Text(e.Name, 14.5, true);
        nameTxt.VerticalAlignment = VerticalAlignment.Center;
        titleRow.Children.Add(nameTxt);
        info.Children.Add(titleRow);

        var infoHdr = Text("Info", 12, true, "InkMutedBrush");
        infoHdr.Margin = new Thickness(0, 2, 0, 8);
        info.Children.Add(infoHdr);

        void MetaRow(string k, string v) {
            if (string.IsNullOrEmpty(v)) return;
            var g = new Grid { Margin = new Thickness(0, 4, 0, 4) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(82) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var kt = Text(k, 12.5, false, "InkMutedBrush");
            var vt = Text(v, 12.5, false, "InkBrush");
            Grid.SetColumn(vt, 1);
            g.Children.Add(kt); g.Children.Add(vt);
            info.Children.Add(g);
        }

        MetaRow("Type", e.Type);
        MetaRow("Tags", e.Label);
        MetaRow("Size", e.Dir ? "—" : e.Size);
        MetaRow("Mode", e.Mode);
        MetaRow("Owner", e.Owner);
        MetaRow("Location", ParentPath(e.Full));

        var actStack = new StackPanel { Margin = new Thickness(0, 16, 0, 0) };
        var pBtn = Btn(actStack, e.Dir ? "Open folder" : "Quick Look", OpenItem, null, true, e.Dir ? VectorIcons.Folder : VectorIcons.Eye);
        pBtn.Margin = new Thickness(0, 0, 0, 6);
        Btn(actStack, "Permissions…", Permissions, null, false, VectorIcons.Shield);
        Btn(actStack, "Add to shelf", Shelf, null, false, VectorIcons.Shelf);
        info.Children.Add(actStack);
    }

    void OpenItem() {
        if (active.Pick.Length != 1) return;
        var e = active.Pick[0];
        if (e.Dir) { Go(e.Full); return; }
        if (e.Bytes > 8 * 1024 * 1024 || e.Type == "Link") throw new IOException("Quick Look supports regular files up to 8 MiB.");
        byte[] bytes = null;
        Job("Reading preview", () => {
            var temp = Directory.CreateTempSubdirectory("VhdView");
            string file = System.IO.Path.Combine(temp.FullName, "preview");
            try { Disk.Call("preview", e.Full, file); bytes = File.ReadAllBytes(file); }
            finally { File.Delete(file); temp.Delete(); }
        }, () => {
            UIElement content;
            if (e.Type is "PNG" or "JPG" or "JPEG" or "GIF" or "BMP") {
                using var stream = new MemoryStream(bytes);
                var bitmap = new BitmapImage(); bitmap.BeginInit(); bitmap.CacheOption = BitmapCacheOption.OnLoad;
                bitmap.DecodePixelWidth = 1100; bitmap.StreamSource = stream; bitmap.EndInit();
                content = new Image { Source = bitmap, Stretch = Stretch.Uniform };
            } else {
                var sample = bytes.AsSpan(0, Math.Min(250000, bytes.Length));
                content = new TextBox {
                    IsReadOnly = true, FontFamily = new("Consolas"), TextWrapping = TextWrapping.Wrap,
                    BorderThickness = new Thickness(0), VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
                    Text = sample.Contains((byte)0) ? Convert.ToHexString(sample[..Math.Min(4096, sample.Length)]) : System.Text.Encoding.UTF8.GetString(sample)
                };
            }
            var win = new Window {
                Owner = this, Content = content, Width = 820, Height = 600, Title = "Quick Look  ·  " + e.Full,
                WindowStartupLocation = WindowStartupLocation.CenterOwner
            };
            ThemeDialog(win);
            win.Background = BrushOf(Pal.CardBg);
            win.PreviewKeyDown += (_, k) => { if (k.Key == Key.Escape) win.Close(); };
            win.ShowDialog();
        });
    }

    Popup activePopup;
    void Menu(params (string name, Action action)[] actions) => ShowArkeMenu(null, actions);

    void ShowArkeMenu((string label, string icon, Action action)[] quickBar, params (string name, Action action)[] actions) {
        if (activePopup != null) activePopup.IsOpen = false;
        var p = Pal;
        var box = new Border {
            CornerRadius = new CornerRadius(10), BorderThickness = new Thickness(1),
            Padding = new Thickness(6), MinWidth = 246,
            Background = BrushOf(p.MenuBg), BorderBrush = BrushOf(p.CardBorder),
            Resources = Resources
        };
        var stack = new StackPanel();
        var pop = new Popup {
            Child = box, Placement = PlacementMode.MousePoint, StaysOpen = false, AllowsTransparency = true
        };
        activePopup = pop;

        if (quickBar != null && quickBar.Length > 0) {
            var qGrid = new UniformGrid { Columns = quickBar.Length, Margin = new Thickness(2, 2, 2, 4) };
            foreach (var (ql, qi, qa) in quickBar) {
                var inner = new StackPanel { HorizontalAlignment = HorizontalAlignment.Center };
                var ic = MakeIcon(qi, 15, p.InkMuted);
                ic.HorizontalAlignment = HorizontalAlignment.Center; ic.Margin = new Thickness(0, 0, 0, 4);
                inner.Children.Add(ic);
                var lbl = new TextBlock { Text = ql, FontSize = 11, Foreground = BrushOf(p.InkMuted), HorizontalAlignment = HorizontalAlignment.Center };
                inner.Children.Add(lbl);
                var qb = new Button { Content = inner, Padding = new Thickness(8, 6, 8, 6), IsEnabled = qa != null, Background = Brushes.Transparent, BorderThickness = new Thickness(0) };
                qb.Click += (_, _) => { pop.IsOpen = false; Safe(qa); };
                qGrid.Children.Add(qb);
            }
            stack.Children.Add(qGrid);
            stack.Children.Add(new Border { Height = 1, Margin = new Thickness(4, 2, 4, 4), Background = BrushOf(p.Divider) });
        }

        foreach (var (name, action) in actions) {
            if (name == "") {
                stack.Children.Add(new Border { Height = 1, Margin = new Thickness(4, 4, 4, 4), Background = BrushOf(p.Divider) });
                continue;
            }
            var parts = name.Split('\t');
            var row = new DockPanel();
            if (parts.Length > 1) {
                var sc = new TextBlock {
                    Text = parts[1], FontSize = 11.5, Foreground = BrushOf(p.InkSubtle),
                    VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(18, 0, 0, 0)
                };
                DockPanel.SetDock(sc, Dock.Right);
                row.Children.Add(sc);
            }
            var lbl = new TextBlock {
                Text = parts[0], FontSize = 13, Foreground = BrushOf(action != null ? p.Ink : p.InkSubtle),
                VerticalAlignment = VerticalAlignment.Center
            };
            row.Children.Add(lbl);

            var itemBtn = new Button {
                Content = row, HorizontalContentAlignment = HorizontalAlignment.Stretch,
                Padding = new Thickness(10, 6, 10, 6), IsEnabled = action != null,
                Background = Brushes.Transparent, BorderThickness = new Thickness(0)
            };
            itemBtn.Click += (_, _) => { pop.IsOpen = false; Safe(action); };
            stack.Children.Add(itemBtn);
        }

        box.Child = stack;
        pop.IsOpen = true;
    }

    void Context() {
        var sel = active.Pick;
        if (sel.Length == 0) {
            ShowArkeMenu(null,
                ("New folder\tCtrl+N", () => Create(true)),
                ("New file", () => Create(false)),
                ("Import files…", () => Import(false)),
                ("Paste here\tCtrl+V", clip.Count == 0 ? null : () => Paste(clip, cut)),
                ("", null),
                ("Copy folder path", () => Clipboard.SetText(active.T.Path)),
                ("Open in new tab\tCtrl+T", () => NewTab(active.T.Path)),
                ("Refresh\tF5", Reload)
            );
            return;
        }
        var e = sel[0]; bool one = sel.Length == 1;
        ShowArkeMenu(
            new[] {
                ("Cut", VectorIcons.Cut, (Action)(() => Collect(true))),
                ("Copy", VectorIcons.Copy, (Action)(() => Collect(false))),
                ("Rename", VectorIcons.Edit, (Action)Rename),
                ("Delete", VectorIcons.Trash, (Action)Delete)
            },
            (e.Dir ? "Open\tEnter" : "Quick Look\tSpace", one ? OpenItem : null),
            ("Open in new tab", one && e.Dir ? () => NewTab(e.Full) : null),
            ("", null),
            ("Paste into folder", one && e.Dir && clip.Count > 0 ? () => Paste(clip, cut, e.Full) : null),
            ("Add to shelf", Shelf),
            ("Set tag…", EditTag),
            ("Copy Linux paths", () => Clipboard.SetText(string.Join("\r\n", sel.Select(x => x.Full)))),
            ("Export to Windows…", Export),
            ("", null),
            ("Permissions (chmod)…", Permissions),
            ("Owner & group (chown)…", OwnerGroup)
        );
    }

    void Shelf() { foreach (var e in active.Pick) if (!shelf.Contains(e.Full)) shelf.Add(e.Full); Sidebar(); }

    void EditTag() {
        var sel = active.Pick; var tag = Ask("Tag for selection (blank removes)", sel[0].Label);
        if (tag == null) return;
        foreach (var e in sel) if (tag == "") tags.Remove(e.Full); else tags[e.Full] = tag;
        Sidebar(); Reload();
    }

    void Collect(bool move) {
        if (active.Pick.Length == 0) return;
        clip = active.Pick.Select(e => e.Full).ToList(); cut = move;
        message.Text = $"{clip.Count} items ready to {(cut ? "move" : "copy")}";
    }

    static string Valid(string name) {
        if (string.IsNullOrWhiteSpace(name) || name is "." or ".." || name.Contains('/') || name.Contains('\0'))
            throw new IOException("Enter a single Linux filename.");
        return name;
    }

    void Change(Action task, Action done = null) => Job("Writing changes…", () => { task(); Disk.Call("flush"); }, () => { done?.Invoke(); Reload(); });

    void Create(bool folder) {
        var name = Ask(folder ? "New directory" : "New file");
        if (name == null) return;
        var dest = Disk.Join(active.T.Path, Valid(name));
        Change(() => Disk.Call(folder ? "mkdir" : "touch", "", dest));
    }

    void Move(string a, string b) { Disk.Call("move", a, b); undo.Push((b, a)); redo.Clear(); }

    void Reverse(Stack<(string from, string to)> src, Stack<(string from, string to)> dst) {
        if (!src.TryPeek(out var op)) { message.Text = "No rename or move to reverse"; return; }
        if (Confirm($"Move {op.from} to {op.to}?")) Change(() => { Disk.Call("move", op.from, op.to); src.Pop(); dst.Push((op.to, op.from)); });
    }

    void Paste(IEnumerable<string> items, bool move, string dest = null) {
        dest ??= active.T.Path;
        var paths = items.ToArray(); if (paths.Length == 0) return;
        Change(() => {
            foreach (var src in paths) {
                if (dest == src || dest.StartsWith(src + "/", StringComparison.Ordinal)) throw new IOException("Cannot paste inside the source.");
                string name = src.Split('/').Last(), target = Disk.Join(dest, name);
                if (move && target == src) continue;
                if (move) Move(src, target);
                else {
                    for (int i = 1; Disk.Call("exists", target) != ""; i++) target = Disk.Join(dest, $"{name} (copy {i})");
                    Disk.Call("copy", src, target);
                }
            }
        }, () => { if (move) clip.Clear(); });
    }

    void Rename() {
        var sel = active.Pick; if (sel.Length == 0) return;
        var pattern = Ask(sel.Length == 1 ? "Rename" : "Batch rename   {n} = number, {name} = original", sel.Length == 1 ? sel[0].Name : "{n}-{name}");
        if (pattern == null) return;
        var ops = sel.Select((e, i) => (e.Full, dest: Disk.Join(ParentPath(e.Full), Valid(sel.Length == 1 ? pattern : pattern.Replace("{n}", (i + 1).ToString()).Replace("{name}", e.Name))))).Where(o => o.Full != o.dest).ToArray();
        if (ops.Select(o => o.dest).Distinct().Count() != ops.Length) throw new IOException("Duplicate target names.");
        Change(() => {
            foreach (var op in ops) if (Disk.Call("exists", op.dest) != "") throw new IOException("Already exists: " + op.dest);
            foreach (var op in ops) Move(op.Full, op.dest);
        });
    }

    void Delete() {
        var sel = active.Pick;
        if (sel.Length > 0 && Confirm($"Permanently delete {sel.Length} items and all contents?\n" + string.Join("\n", sel.Take(8).Select(e => e.Full))))
            Change(() => { undo.Clear(); redo.Clear(); foreach (var e in sel) Disk.Call("delete", e.Full); });
    }

    void Permissions() => ShowPropertiesDialog(false);
    void OwnerGroup() => ShowPropertiesDialog(true);

    void ShowPropertiesDialog(bool focusOwner) {
        var sel = active.Pick;
        if (sel.Length == 0) return;

        uint mode = sel[0].Bits & 4095;
        uint uid = sel[0].Uid, gid = sel[0].Gid;
        bool hasDir = sel.Any(e => e.Dir);
        bool syncing = false;

        var rootPanel = new StackPanel { Margin = new Thickness(22), Width = 400 };
        var win = new Window {
            Title = sel.Length == 1 ? $"Permissions & Owner  ·  {sel[0].Name}" : $"Permissions & Owner  ·  {sel.Length} items",
            Owner = this, WindowStartupLocation = WindowStartupLocation.CenterOwner,
            SizeToContent = SizeToContent.WidthAndHeight, Content = rootPanel, ResizeMode = ResizeMode.NoResize
        };
        ThemeDialog(win);

        rootPanel.Children.Add(Text(sel.Length == 1 ? sel[0].Full : $"{sel.Length} selected items", 12, false, "InkMutedBrush"));

        // Permissions Matrix
        var permHdr = Text("Permissions (chmod)", 14, true);
        permHdr.Margin = new Thickness(0, 12, 0, 8);
        rootPanel.Children.Add(permHdr);

        var matrix = new Grid { Margin = new Thickness(0, 0, 0, 10) };
        for (int c = 0; c < 4; c++) matrix.ColumnDefinitions.Add(new ColumnDefinition { Width = c == 0 ? new GridLength(95) : new GridLength(1, GridUnitType.Star) });
        for (int r = 0; r < 5; r++) matrix.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

        void AddCell(UIElement el, int r, int c) { Grid.SetRow(el, r); Grid.SetColumn(el, c); matrix.Children.Add(el); }
        AddCell(Text("Read", 12, true, "InkMutedBrush"), 0, 1);
        AddCell(Text("Write", 12, true, "InkMutedBrush"), 0, 2);
        AddCell(Text("Execute", 12, true, "InkMutedBrush"), 0, 3);

        var boxes = new CheckBox[12]; // bits 0..11
        CheckBox MakeCheck(int bit, string label = "") {
            var cb = new CheckBox {
                Content = label, IsChecked = (mode & (1u << bit)) != 0,
                Foreground = BrushOf(Pal.Ink), Margin = new Thickness(0, 5, 0, 5), VerticalAlignment = VerticalAlignment.Center
            };
            boxes[bit] = cb;
            return cb;
        }

        string[] roles = ["Owner", "Group", "Other"];
        int[] baseBits = [6, 3, 0];
        for (int r = 0; r < 3; r++) {
            var lbl = Text(roles[r], 13, false);
            lbl.VerticalAlignment = VerticalAlignment.Center;
            AddCell(lbl, r + 1, 0);
            AddCell(MakeCheck(baseBits[r] + 2), r + 1, 1);
            AddCell(MakeCheck(baseBits[r] + 1), r + 1, 2);
            AddCell(MakeCheck(baseBits[r] + 0), r + 1, 3);
        }
        var specLbl = Text("Special", 13, false);
        specLbl.VerticalAlignment = VerticalAlignment.Center;
        AddCell(specLbl, 4, 0);
        AddCell(MakeCheck(11, "SUID"), 4, 1);
        AddCell(MakeCheck(10, "SGID"), 4, 2);
        AddCell(MakeCheck(9, "Sticky"), 4, 3);
        rootPanel.Children.Add(matrix);

        // Octal & Symbolic row
        var modeRow = new DockPanel { Margin = new Thickness(0, 0, 0, 14) };
        var symLabel = Text("", 12.5, false, "InkMutedBrush");
        symLabel.VerticalAlignment = VerticalAlignment.Center;
        symLabel.Margin = new Thickness(12, 0, 0, 0);
        DockPanel.SetDock(symLabel, Dock.Right);
        var octBox = new TextBox { Width = 90, Text = Convert.ToString(mode, 8).PadLeft(4, '0'), FontFamily = new("Consolas") };
        var octLbl = Text("Octal mode:", 13, false);
        octLbl.VerticalAlignment = VerticalAlignment.Center;
        octLbl.Margin = new Thickness(0, 0, 10, 0);
        DockPanel.SetDock(octLbl, Dock.Left);
        modeRow.Children.Add(octLbl);
        modeRow.Children.Add(symLabel);
        modeRow.Children.Add(octBox);
        rootPanel.Children.Add(modeRow);

        string Symbolic(uint m) {
            char[] s = new char[9];
            for (int i = 0; i < 9; i++) s[i] = ((m >> (8 - i)) & 1) != 0 ? "rwxrwxrwx"[i] : '-';
            if ((m & 0x800) != 0) s[2] = s[2] == 'x' ? 's' : 'S';
            if ((m & 0x400) != 0) s[5] = s[5] == 'x' ? 's' : 'S';
            if ((m & 0x200) != 0) s[8] = s[8] == 'x' ? 't' : 'T';
            return new string(s);
        }
        symLabel.Text = Symbolic(mode);

        void SyncFromChecks() {
            if (syncing) return;
            syncing = true;
            uint m = 0;
            for (int i = 0; i < 12; i++) if (boxes[i].IsChecked == true) m |= 1u << i;
            mode = m;
            octBox.Text = Convert.ToString(m, 8).PadLeft(4, '0');
            symLabel.Text = Symbolic(m);
            syncing = false;
        }
        foreach (var cb in boxes) cb.Click += (_, _) => SyncFromChecks();

        octBox.TextChanged += (_, _) => {
            if (syncing) return;
            var raw = octBox.Text.Trim();
            if (raw.Length is >= 3 and <= 4 && raw.All(c => c is >= '0' and <= '7')) {
                syncing = true;
                mode = Convert.ToUInt32(raw, 8);
                for (int i = 0; i < 12; i++) boxes[i].IsChecked = (mode & (1u << i)) != 0;
                symLabel.Text = Symbolic(mode);
                syncing = false;
            }
        };

        rootPanel.Children.Add(new Border { Height = 1, Margin = new Thickness(0, 2, 0, 12), Background = BrushOf(Pal.Divider) });

        // Owner & Group
        var ownHdr = Text("Owner & Group (chown)", 14, true);
        ownHdr.Margin = new Thickness(0, 0, 0, 8);
        rootPanel.Children.Add(ownHdr);

        var ownGrid = new Grid { Margin = new Thickness(0, 0, 0, 10) };
        ownGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(50) });
        ownGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        ownGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(16) });
        ownGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(50) });
        ownGrid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

        var uidLbl = Text("UID:", 13); uidLbl.VerticalAlignment = VerticalAlignment.Center;
        var uidBox = new TextBox { Text = uid.ToString() };
        var gidLbl = Text("GID:", 13); gidLbl.VerticalAlignment = VerticalAlignment.Center;
        var gidBox = new TextBox { Text = gid.ToString() };
        Grid.SetColumn(uidLbl, 0); Grid.SetColumn(uidBox, 1);
        Grid.SetColumn(gidLbl, 3); Grid.SetColumn(gidBox, 4);
        ownGrid.Children.Add(uidLbl); ownGrid.Children.Add(uidBox);
        ownGrid.Children.Add(gidLbl); ownGrid.Children.Add(gidBox);
        rootPanel.Children.Add(ownGrid);

        var presets = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 12) };
        Btn(presets, "root (0:0)", () => { uidBox.Text = "0"; gidBox.Text = "0"; });
        Btn(presets, "system (1000:1000)", () => { uidBox.Text = "1000"; gidBox.Text = "1000"; });
        Btn(presets, "shell (2000:2000)", () => { uidBox.Text = "2000"; gidBox.Text = "2000"; });
        rootPanel.Children.Add(presets);

        var recCheck = new CheckBox {
            Content = "Apply recursively to all subdirectories and files",
            Foreground = BrushOf(Pal.Ink),
            IsEnabled = hasDir,
            Visibility = hasDir ? Visibility.Visible : Visibility.Collapsed,
            Margin = new Thickness(0, 0, 0, 16)
        };
        rootPanel.Children.Add(recCheck);

        var btnRow = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        Btn(btnRow, "Cancel", () => win.DialogResult = false);
        var applyBtn = Btn(btnRow, "Apply", () => {
            var raw = octBox.Text.Trim();
            if (raw.Length is < 3 or > 4 || raw.Any(c => c < '0' || c > '7')) {
                Error(new IOException("Use 3 or 4 octal digits for mode."));
                return;
            }
            if (!uint.TryParse(uidBox.Text.Trim(), out uint newUid) || !uint.TryParse(gidBox.Text.Trim(), out uint newGid)) {
                Error(new IOException("UID and GID must be non-negative integers."));
                return;
            }
            mode = Convert.ToUInt32(raw, 8);
            uid = newUid; gid = newGid;
            win.DialogResult = true;
        }, null, true);
        applyBtn.IsDefault = true;
        rootPanel.Children.Add(btnRow);

        win.Loaded += (_, _) => {
            if (focusOwner) { uidBox.Focus(); uidBox.SelectAll(); }
            else { octBox.Focus(); octBox.SelectAll(); }
        };

        if (win.ShowDialog() == true) {
            bool rec = recCheck.IsChecked == true;
            Change(() => {
                foreach (var e in sel) {
                    Disk.Call("chmod", e.Full, rec ? "recursive" : "", mode);
                    Disk.Call("chown", e.Full, gid.ToString(), uid);
                }
            });
        }
    }

    void Import(bool folder) {
        if (folder) { var d = new OpenFolderDialog(); if (d.ShowDialog() == true) ImportPaths([d.FolderName], active.T.Path); }
        else { var d = new OpenFileDialog { Multiselect = true }; if (d.ShowDialog() == true) ImportPaths(d.FileNames, active.T.Path); }
    }

    void ImportPaths(string[] hosts, string dest) => Change(() => {
        foreach (string h in hosts) Disk.Call(Directory.Exists(h) ? "import" : "importFile", h, Disk.Join(dest, Valid(System.IO.Path.GetFileName(h))));
    });

    void Export() {
        var sel = active.Pick; if (sel.Length == 0) return;
        var d = new OpenFolderDialog(); if (d.ShowDialog() != true) return;
        var folder = d.FolderName;
        Job("Exporting…", () => { foreach (var e in sel) ExportEntry(e, folder); });
    }

    void Compare() {
        if (!split) ToggleSplit();
        foreach (var (p, q) in new[] { (left, right), (right, left) }) {
            var other = q.T.Rows.ToDictionary(e => e.Name);
            p.Files.UnselectAll();
            foreach (Entry e in p.Files.Items)
                if (!other.TryGetValue(e.Name, out var o) || e.Dir != o.Dir || e.Bytes != o.Bytes || e.Bits != o.Bits || e.Owner != o.Owner)
                    p.Files.SelectedItems.Add(e);
        }
        message.Text = "Selected differences by name, type, size, mode and owner.";
    }

    void Find() {
        var query = Ask("Find names below " + active.T.Path); if (string.IsNullOrWhiteSpace(query)) return;
        var basePath = active.T.Path; List<Entry> hits = new();
        Job("Searching folders…", () => {
            Queue<string> dirs = new(); dirs.Enqueue(basePath);
            int visited = 0;
            while (dirs.Count > 0 && hits.Count < 1000 && visited++ < 10000) {
                foreach (var e in Disk.List(dirs.Dequeue())) {
                    if (e.Name.Contains(query, StringComparison.OrdinalIgnoreCase)) hits.Add(e);
                    if (e.Dir && e.Type != "Link" && e.Full.Length < 4096) dirs.Enqueue(e.Full);
                }
            }
        }, () => {
            var list = new ListBox { ItemsSource = hits, DisplayMemberPath = "Full", Background = BrushOf(Pal.CardBg), Foreground = BrushOf(Pal.Ink), BorderThickness = new Thickness(0) };
            var w = new Window {
                Owner = this, Content = list, Title = $"{hits.Count} matches · double-click to reveal",
                Width = 740, Height = 510, WindowStartupLocation = WindowStartupLocation.CenterOwner
            };
            ThemeDialog(w);
            w.Background = BrushOf(Pal.CardBg);
            list.MouseDoubleClick += (_, _) => { if (list.SelectedItem is Entry) w.DialogResult = true; };
            if (w.ShowDialog() == true && list.SelectedItem is Entry e) {
                Go(ParentPath(e.Full)); active.Files.SelectedItem = active.T.Rows.Find(x => x.Full == e.Full); active.Files.ScrollIntoView(active.Files.SelectedItem);
            }
        });
    }

    void Keys(object sender, KeyEventArgs e) {
        if (!mounted || busy || Keyboard.FocusedElement is TextBox) return;
        bool ctrl = Keyboard.Modifiers.HasFlag(ModifierKeys.Control);
        Action a = ctrl ? e.Key switch {
            Key.T => () => NewTab(active.T.Path),
            Key.W => () => CloseTab(active, active.T),
            Key.L => Address,
            Key.F => () => { titleSearch.Focus(); titleSearch.SelectAll(); },
            Key.C => () => Collect(false),
            Key.X => () => Collect(true),
            Key.V => () => Paste(clip, cut),
            Key.Z => () => Reverse(undo, redo),
            Key.Y => () => Reverse(redo, undo),
            Key.N => () => Create(true),
            _ => null
        } : e.Key switch {
            Key.F2 => Rename,
            Key.F5 => Reload,
            Key.F6 => ToggleSplit,
            Key.Delete => Delete,
            Key.Back => () => Go(ParentPath(active.T.Path)),
            Key.Enter or Key.Space => OpenItem,
            _ => null
        };
        if (a != null) { e.Handled = true; Safe(a); }
    }
}
