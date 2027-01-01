using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

partial class Explorer {
    record Palette(
        string ShellBg,
        string CardBg,
        string CardBorder,
        string SurfaceBg,
        string SurfaceHover,
        string PillSelected,
        string PillSelectedBorder,
        string Accent,
        string AccentHover,
        string AccentText,
        string Ink,
        string InkMuted,
        string InkSubtle,
        string Divider,
        string MenuBg,
        string SearchBg,
        string PreviewBg,
        string DangerBg
    );

    static readonly Palette DarkPalette = new(
        ShellBg: "#1F1B18",
        CardBg: "#171412",
        CardBorder: "#2E2824",
        SurfaceBg: "#27221F",
        SurfaceHover: "#302A26",
        PillSelected: "#4C3629",
        PillSelectedBorder: "#78503A",
        Accent: "#D97742",
        AccentHover: "#E58754",
        AccentText: "#FFFFFF",
        Ink: "#F4EFEA",
        InkMuted: "#ADA39B",
        InkSubtle: "#7A716A",
        Divider: "#2B2521",
        MenuBg: "#25211E",
        SearchBg: "#2B2623",
        PreviewBg: "#211D1A",
        DangerBg: "#C42B1C"
    );

    static readonly Palette LightPalette = new(
        ShellBg: "#ECE3DA",
        CardBg: "#FBF9F7",
        CardBorder: "#DFD4C9",
        SurfaceBg: "#F3ECE5",
        SurfaceHover: "#E6DDD3",
        PillSelected: "#EAD7C9",
        PillSelectedBorder: "#D2B19B",
        Accent: "#C2410C",
        AccentHover: "#D4521D",
        AccentText: "#FFFFFF",
        Ink: "#231E1A",
        InkMuted: "#6B6159",
        InkSubtle: "#9A8F86",
        Divider: "#E4DAD0",
        MenuBg: "#FFFFFF",
        SearchBg: "#E3D8CD",
        PreviewBg: "#F2EBE4",
        DangerBg: "#C42B1C"
    );

    bool darkTheme = true;
    Palette Pal => darkTheme ? DarkPalette : LightPalette;
    static SolidColorBrush BrushOf(string hex) {
        var b = (SolidColorBrush)new BrushConverter().ConvertFromString(hex);
        b.Freeze();
        return b;
    }

    static class VectorIcons {
        public const string Back = "M15 6 L9 12 L15 18";
        public const string Forward = "M9 6 L15 12 L9 18";
        public const string Up = "M12 19 V5 M6 11 L12 5 L18 11";
        public const string Refresh = "M20 12 A8 8 0 1 1 17.6 6.4 M20 4 V9 H15";
        public const string Edit = "M4 20 H8 L18.5 9.5 A2.1 2.1 0 0 0 15.5 6.5 L5 17 Z M13.5 8.5 L16.5 11.5";
        public const string Sidebar = "M3 5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 V19 A2 2 0 0 1 19 21 H5 A2 2 0 0 1 3 19 Z M9 3 V21";
        public const string Search = "M11 4 A7 7 0 1 0 11 18 A7 7 0 1 0 11 4 Z M16.5 16.5 L21 21";
        public const string Home = "M3 10.5 L12 3 L21 10.5 V20 A1 1 0 0 1 20 21 H15 V14 H9 V21 H4 A1 1 0 0 1 3 20 Z";
        public const string Pin = "M15 3 L21 9 L19 11 L17 10 L13 14 L14 18 L12 20 L8 16 L4 20 L8 16 L4 12 L6 10 L10 11 L14 7 L13 5 Z";
        public const string Folder = "M3 6 A2 2 0 0 1 5 4 H9.5 L11.5 6.5 H19 A2 2 0 0 1 21 8.5 V18 A2 2 0 0 1 19 20 H5 A2 2 0 0 1 3 18 Z";
        public const string Drive = "M4 6 A2 2 0 0 1 6 4 H18 A2 2 0 0 1 20 6 V18 A2 2 0 0 1 18 20 H6 A2 2 0 0 1 4 18 Z M4 14 H20 M16 17 H17";
        public const string Plus = "M12 5 V19 M5 12 H19";
        public const string Close = "M6 6 L18 18 M18 6 L6 18";
        public const string Min = "M5 12 H19";
        public const string Max = "M5 5 H19 V19 H5 Z";
        public const string Restore = "M5 8 H16 V19 H5 Z M8 8 V5 H19 V16 H16";
        public const string Import = "M12 3 V15 M7 10 L12 15 L17 10 M4 17 V19 A2 2 0 0 0 6 21 H18 A2 2 0 0 0 20 19 V17";
        public const string Export = "M12 15 V3 M7 8 L12 3 L17 8 M4 17 V19 A2 2 0 0 0 6 21 H18 A2 2 0 0 0 20 19 V17";
        public const string Cut = "M6 6 A2.5 2.5 0 1 0 6 11 A2.5 2.5 0 1 0 6 6 Z M6 13 A2.5 2.5 0 1 0 6 18 A2.5 2.5 0 1 0 6 13 Z M20 5 L8.5 14.5 M20 19 L8.5 9.5";
        public const string Copy = "M9 9 H19 A2 2 0 0 1 21 11 V19 A2 2 0 0 1 19 21 H11 A2 2 0 0 1 9 19 Z M5 15 H4 A2 2 0 0 1 2 13 V5 A2 2 0 0 1 4 3 H12 A2 2 0 0 1 14 5 V6";
        public const string Paste = "M9 4 H15 V7 H9 Z M7 5 H5 A2 2 0 0 0 3 7 V19 A2 2 0 0 0 5 21 H19 A2 2 0 0 0 21 19 V7 A2 2 0 0 0 19 5 H17";
        public const string Trash = "M4 7 H20 M10 11 V17 M14 11 V17 M5 7 L6 19 A2 2 0 0 0 8 21 H16 A2 2 0 0 0 18 19 L19 7 M9 7 V4 H15 V7";
        public const string Sort = "M7 4 V20 M3 16 L7 20 L11 16 M17 20 V4 M13 8 L17 4 L21 8";
        public const string View = "M4 6 H20 M4 12 H20 M4 18 H20";
        public const string Split = "M3 5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 V19 A2 2 0 0 1 19 21 H5 A2 2 0 0 1 3 19 Z M12 3 V21";
        public const string Inspector = "M3 5 A2 2 0 0 1 5 3 H19 A2 2 0 0 1 21 5 V19 A2 2 0 0 1 19 21 H5 A2 2 0 0 1 3 19 Z M15 3 V21";
        public const string Undo = "M9 14 L4 9 L9 4 M4 9 H14.5 A5.5 5.5 0 0 1 20 14.5 A5.5 5.5 0 0 1 14.5 20 H11";
        public const string Redo = "M15 14 L20 9 L15 4 M20 9 H9.5 A5.5 5.5 0 0 0 4 14.5 A5.5 5.5 0 0 0 9.5 20 H13";
        public const string Settings = "M12 8 A4 4 0 1 0 12 16 A4 4 0 1 0 12 8 Z M12 2 V4 M12 20 V22 M4.9 4.9 L6.3 6.3 M17.7 17.7 L19.1 19.1 M2 12 H4 M20 12 H22 M4.9 19.1 L6.3 17.7 M17.7 6.3 L19.1 4.9";
        public const string Theme = "M12 3 A9 9 0 1 0 21 12 A7 7 0 0 1 12 3 Z";
        public const string Shelf = "M4 13 L6 5 H18 L20 13 V19 A2 2 0 0 1 18 21 H6 A2 2 0 0 1 4 19 Z M4 13 H9 L10.5 16 H13.5 L15 13 H20";
        public const string Tag = "M6 3 H18 V21 L12 16 L6 21 Z";
        public const string Shield = "M12 3 L19 6 V11 C19 16 15.5 19.5 12 21 C8.5 19.5 5 16 5 11 V6 Z";
        public const string User = "M12 4 A4 4 0 1 0 12 12 A4 4 0 1 0 12 4 Z M5 20 A7 7 0 0 1 19 20";
        public const string Compare = "M9 4 H5 A2 2 0 0 0 3 6 V18 A2 2 0 0 0 5 20 H9 M15 4 H19 A2 2 0 0 1 21 6 V18 A2 2 0 0 1 19 20 H15 M12 2 V22";
        public const string ChevronRight = "M9 6 L15 12 L9 18";
        public const string ChevronDown = "M6 9 L12 15 L18 9";
        public const string Eye = "M2 12 C5 7 8.5 5 12 5 C15.5 5 19 7 22 12 C19 17 15.5 19 12 19 C8.5 19 5 17 2 12 Z M12 9 A3 3 0 1 0 12 15 A3 3 0 1 0 12 9 Z";
        public const string Eject = "M12 5 L5 14 H19 Z M5 18 H19";
    }

    static FrameworkElement MakeIcon(string data, double size = 15, string hex = null, double stroke = 1.6) {
        var path = new Path {
            Data = Geometry.Parse(data),
            Stroke = hex != null ? BrushOf(hex) : null,
            StrokeThickness = stroke,
            StrokeStartLineCap = PenLineCap.Round,
            StrokeEndLineCap = PenLineCap.Round,
            StrokeLineJoin = PenLineJoin.Round,
            Stretch = Stretch.Uniform,
            Width = size,
            Height = size
        };
        if (hex == null) {
            path.SetResourceReference(Shape.StrokeProperty, "InkMutedBrush");
        }
        return path;
    }

    static readonly string[] TagColors = ["#2EA043", "#D97742", "#3B82F6", "#A855F7", "#EC4899"];
    static string TagColorFor(string tag) {
        if (string.IsNullOrEmpty(tag)) return TagColors[0];
        int h = 0;
        foreach (char c in tag) h = (h * 31 + c) & 0x7fffffff;
        return TagColors[h % TagColors.Length];
    }

    void ApplyThemeResources() {
        var p = Pal;
        var dict = new ResourceDictionary();
        dict["ShellBrush"] = BrushOf(p.ShellBg);
        dict["CardBrush"] = BrushOf(p.CardBg);
        dict["CardBorderBrush"] = BrushOf(p.CardBorder);
        dict["SurfaceBrush"] = BrushOf(p.SurfaceBg);
        dict["SurfaceHoverBrush"] = BrushOf(p.SurfaceHover);
        dict["PillSelectedBrush"] = BrushOf(p.PillSelected);
        dict["PillSelectedBorderBrush"] = BrushOf(p.PillSelectedBorder);
        dict["AccentBrush"] = BrushOf(p.Accent);
        dict["AccentHoverBrush"] = BrushOf(p.AccentHover);
        dict["AccentTextBrush"] = BrushOf(p.AccentText);
        dict["InkBrush"] = BrushOf(p.Ink);
        dict["InkMutedBrush"] = BrushOf(p.InkMuted);
        dict["InkSubtleBrush"] = BrushOf(p.InkSubtle);
        dict["DividerBrush"] = BrushOf(p.Divider);
        dict["MenuBrush"] = BrushOf(p.MenuBg);
        dict["SearchBrush"] = BrushOf(p.SearchBg);
        dict["PreviewBrush"] = BrushOf(p.PreviewBg);
        dict["DangerBrush"] = BrushOf(p.DangerBg);

        // Button style
        var btnStyle = new Style(typeof(Button));
        btnStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.Ink)));
        btnStyle.Setters.Add(new Setter(BackgroundProperty, Brushes.Transparent));
        btnStyle.Setters.Add(new Setter(BorderThicknessProperty, new Thickness(0)));
        btnStyle.Setters.Add(new Setter(PaddingProperty, new Thickness(8, 5, 8, 5)));
        btnStyle.Setters.Add(new Setter(CursorProperty, System.Windows.Input.Cursors.Hand));
        var btnTpl = new ControlTemplate(typeof(Button));
        var btnBorder = new FrameworkElementFactory(typeof(Border));
        btnBorder.Name = "bd";
        btnBorder.SetValue(Border.BackgroundProperty, new TemplateBindingExtension(BackgroundProperty));
        btnBorder.SetValue(Border.BorderBrushProperty, new TemplateBindingExtension(BorderBrushProperty));
        btnBorder.SetValue(Border.BorderThicknessProperty, new TemplateBindingExtension(BorderThicknessProperty));
        btnBorder.SetValue(Border.CornerRadiusProperty, new CornerRadius(7));
        btnBorder.SetValue(Border.PaddingProperty, new TemplateBindingExtension(PaddingProperty));
        var cp = new FrameworkElementFactory(typeof(ContentPresenter));
        cp.SetValue(ContentPresenter.VerticalAlignmentProperty, VerticalAlignment.Center);
        cp.SetValue(ContentPresenter.HorizontalAlignmentProperty, new TemplateBindingExtension(HorizontalContentAlignmentProperty));
        btnBorder.AppendChild(cp);
        btnTpl.VisualTree = btnBorder;
        var hoverTrig = new Trigger { Property = IsMouseOverProperty, Value = true };
        hoverTrig.Setters.Add(new Setter(Border.BackgroundProperty, BrushOf(p.SurfaceHover), "bd"));
        btnTpl.Triggers.Add(hoverTrig);
        btnStyle.Setters.Add(new Setter(TemplateProperty, btnTpl));
        dict[typeof(Button)] = btnStyle;

        // ListViewItem style (Arke pill rows)
        dict[typeof(ListViewItem)] = BuildListItemStyle(true);

        // GridViewColumnHeader style
        var hdrStyle = new Style(typeof(GridViewColumnHeader));
        hdrStyle.Setters.Add(new Setter(BackgroundProperty, Brushes.Transparent));
        hdrStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.InkMuted)));
        hdrStyle.Setters.Add(new Setter(FontSizeProperty, 12.0));
        hdrStyle.Setters.Add(new Setter(FontWeightProperty, FontWeights.Medium));
        hdrStyle.Setters.Add(new Setter(PaddingProperty, new Thickness(10, 8, 8, 8)));
        hdrStyle.Setters.Add(new Setter(BorderThicknessProperty, new Thickness(0)));
        hdrStyle.Setters.Add(new Setter(HorizontalContentAlignmentProperty, HorizontalAlignment.Left));
        var hdrTpl = new ControlTemplate(typeof(GridViewColumnHeader));
        var hdrBd = new FrameworkElementFactory(typeof(Border));
        hdrBd.SetValue(Border.BackgroundProperty, Brushes.Transparent);
        hdrBd.SetValue(Border.PaddingProperty, new TemplateBindingExtension(PaddingProperty));
        var hdrCp = new FrameworkElementFactory(typeof(ContentPresenter));
        hdrCp.SetValue(ContentPresenter.VerticalAlignmentProperty, VerticalAlignment.Center);
        hdrCp.SetValue(ContentPresenter.HorizontalAlignmentProperty, HorizontalAlignment.Left);
        hdrBd.AppendChild(hdrCp);
        hdrTpl.VisualTree = hdrBd;
        hdrStyle.Setters.Add(new Setter(TemplateProperty, hdrTpl));
        dict[typeof(GridViewColumnHeader)] = hdrStyle;

        // TextBox style (rounded + themed focus)
        var tbStyle = new Style(typeof(TextBox));
        tbStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.Ink)));
        tbStyle.Setters.Add(new Setter(TextBox.CaretBrushProperty, BrushOf(p.Ink)));
        tbStyle.Setters.Add(new Setter(BackgroundProperty, BrushOf(p.SearchBg)));
        tbStyle.Setters.Add(new Setter(BorderBrushProperty, BrushOf(p.CardBorder)));
        tbStyle.Setters.Add(new Setter(BorderThicknessProperty, new Thickness(1)));
        tbStyle.Setters.Add(new Setter(PaddingProperty, new Thickness(10, 6, 10, 6)));
        var tbTpl = new ControlTemplate(typeof(TextBox));
        var tbBd = new FrameworkElementFactory(typeof(Border));
        tbBd.Name = "tbBd";
        tbBd.SetValue(Border.BackgroundProperty, new TemplateBindingExtension(BackgroundProperty));
        tbBd.SetValue(Border.BorderBrushProperty, new TemplateBindingExtension(BorderBrushProperty));
        tbBd.SetValue(Border.BorderThicknessProperty, new TemplateBindingExtension(BorderThicknessProperty));
        tbBd.SetValue(Border.CornerRadiusProperty, new CornerRadius(6));
        var tbSv = new FrameworkElementFactory(typeof(ScrollViewer));
        tbSv.Name = "PART_ContentHost";
        tbBd.AppendChild(tbSv);
        tbTpl.VisualTree = tbBd;
        var tbFocus = new Trigger { Property = IsKeyboardFocusedProperty, Value = true };
        tbFocus.Setters.Add(new Setter(Border.BorderBrushProperty, BrushOf(p.Accent), "tbBd"));
        tbTpl.Triggers.Add(tbFocus);
        tbStyle.Setters.Add(new Setter(TemplateProperty, tbTpl));
        dict[typeof(TextBox)] = tbStyle;

        // CheckBox style (themed rounded box)
        var cbStyle = new Style(typeof(CheckBox));
        cbStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.Ink)));
        cbStyle.Setters.Add(new Setter(CursorProperty, System.Windows.Input.Cursors.Hand));
        var cbTpl = new ControlTemplate(typeof(CheckBox));
        var cbRow = new FrameworkElementFactory(typeof(StackPanel));
        cbRow.SetValue(StackPanel.OrientationProperty, Orientation.Horizontal);
        var cbBox = new FrameworkElementFactory(typeof(Border));
        cbBox.Name = "cbBox";
        cbBox.SetValue(WidthProperty, 16.0);
        cbBox.SetValue(HeightProperty, 16.0);
        cbBox.SetValue(Border.CornerRadiusProperty, new CornerRadius(4));
        cbBox.SetValue(Border.BorderThicknessProperty, new Thickness(1));
        cbBox.SetValue(Border.BackgroundProperty, BrushOf(p.SearchBg));
        cbBox.SetValue(Border.BorderBrushProperty, BrushOf(p.CardBorder));
        cbBox.SetValue(VerticalAlignmentProperty, VerticalAlignment.Center);
        var cbTick = new FrameworkElementFactory(typeof(Path));
        cbTick.Name = "cbTick";
        cbTick.SetValue(Path.DataProperty, Geometry.Parse("M3.5 8.5 L6.5 11.5 L12.5 4.5"));
        cbTick.SetValue(Shape.StrokeProperty, BrushOf(p.AccentText));
        cbTick.SetValue(Shape.StrokeThicknessProperty, 1.8);
        cbTick.SetValue(Shape.StrokeStartLineCapProperty, PenLineCap.Round);
        cbTick.SetValue(Shape.StrokeEndLineCapProperty, PenLineCap.Round);
        cbTick.SetValue(VisibilityProperty, Visibility.Collapsed);
        cbBox.AppendChild(cbTick);
        cbRow.AppendChild(cbBox);
        var cbCp = new FrameworkElementFactory(typeof(ContentPresenter));
        cbCp.SetValue(MarginProperty, new Thickness(8, 0, 0, 0));
        cbCp.SetValue(VerticalAlignmentProperty, VerticalAlignment.Center);
        cbRow.AppendChild(cbCp);
        cbTpl.VisualTree = cbRow;
        var cbChecked = new Trigger { Property = System.Windows.Controls.Primitives.ToggleButton.IsCheckedProperty, Value = true };
        cbChecked.Setters.Add(new Setter(Border.BackgroundProperty, BrushOf(p.Accent), "cbBox"));
        cbChecked.Setters.Add(new Setter(Border.BorderBrushProperty, BrushOf(p.Accent), "cbBox"));
        cbChecked.Setters.Add(new Setter(VisibilityProperty, Visibility.Visible, "cbTick"));
        var cbHover = new Trigger { Property = IsMouseOverProperty, Value = true };
        cbHover.Setters.Add(new Setter(Border.BorderBrushProperty, BrushOf(p.Accent), "cbBox"));
        cbTpl.Triggers.Add(cbChecked);
        cbTpl.Triggers.Add(cbHover);
        cbStyle.Setters.Add(new Setter(TemplateProperty, cbTpl));
        dict[typeof(CheckBox)] = cbStyle;

        // ToolTip style
        var ttStyle = new Style(typeof(ToolTip));
        ttStyle.Setters.Add(new Setter(BackgroundProperty, BrushOf(p.MenuBg)));
        ttStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.Ink)));
        ttStyle.Setters.Add(new Setter(BorderBrushProperty, BrushOf(p.CardBorder)));
        ttStyle.Setters.Add(new Setter(BorderThicknessProperty, new Thickness(1)));
        ttStyle.Setters.Add(new Setter(PaddingProperty, new Thickness(8, 4, 8, 4)));
        ttStyle.Setters.Add(new Setter(FontSizeProperty, 12.0));
        dict[typeof(ToolTip)] = ttStyle;

        // ScrollBar slim style
        var sbStyle = new Style(typeof(System.Windows.Controls.Primitives.ScrollBar));
        sbStyle.Setters.Add(new Setter(WidthProperty, 6.0));
        sbStyle.Setters.Add(new Setter(MinWidthProperty, 6.0));
        dict[typeof(System.Windows.Controls.Primitives.ScrollBar)] = sbStyle;

        Resources = dict;
        Background = BrushOf(p.ShellBg);
        Foreground = BrushOf(p.Ink);
    }

    [System.Runtime.InteropServices.DllImport("dwmapi.dll")]
    static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    struct POINT { public int x, y; }
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    struct MINMAXINFO { public POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize; }
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    struct RECT { public int left, top, right, bottom; }
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential, CharSet = System.Runtime.InteropServices.CharSet.Auto)]
    struct MONITORINFO { public int cbSize; public RECT rcMonitor, rcWork; public int dwFlags; }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern IntPtr MonitorFromWindow(IntPtr hwnd, int dwFlags);
    [System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Auto)]
    static extern bool GetMonitorInfo(IntPtr hMonitor, ref MONITORINFO lpmi);

    void HookMaximizeWorkArea() {
        SourceInitialized += (_, _) => {
            var hwnd = new System.Windows.Interop.WindowInteropHelper(this).Handle;
            var src = System.Windows.Interop.HwndSource.FromHwnd(hwnd);
            src?.AddHook((IntPtr h, int msg, IntPtr wParam, IntPtr lParam, ref bool handled) => {
                if (msg == 0x0024) { // WM_GETMINMAXINFO
                    var mmi = System.Runtime.InteropServices.Marshal.PtrToStructure<MINMAXINFO>(lParam);
                    var monitor = MonitorFromWindow(h, 2 /* MONITOR_DEFAULTTONEAREST */);
                    if (monitor != IntPtr.Zero) {
                        var info = new MONITORINFO { cbSize = System.Runtime.InteropServices.Marshal.SizeOf<MONITORINFO>() };
                        if (GetMonitorInfo(monitor, ref info)) {
                            mmi.ptMaxPosition.x = Math.Abs(info.rcWork.left - info.rcMonitor.left);
                            mmi.ptMaxPosition.y = Math.Abs(info.rcWork.top - info.rcMonitor.top);
                            mmi.ptMaxSize.x = Math.Abs(info.rcWork.right - info.rcWork.left);
                            mmi.ptMaxSize.y = Math.Abs(info.rcWork.bottom - info.rcWork.top);
                        }
                    }
                    System.Runtime.InteropServices.Marshal.StructureToPtr(mmi, lParam, true);
                }
                return IntPtr.Zero;
            });
        };
    }

    void ThemeDialog(Window w) {
        w.Background = BrushOf(Pal.MenuBg);
        w.Foreground = BrushOf(Pal.Ink);
        w.Resources = Resources;
        w.SourceInitialized += (_, _) => {
            var hwnd = new System.Windows.Interop.WindowInteropHelper(w).Handle;
            int dark = darkTheme ? 1 : 0;
            DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int));
        };
    }

    Style BuildListItemStyle(bool details) {
        var p = Pal;
        var lviStyle = new Style(typeof(ListViewItem));
        lviStyle.Setters.Add(new Setter(ForegroundProperty, BrushOf(p.Ink)));
        lviStyle.Setters.Add(new Setter(BackgroundProperty, Brushes.Transparent));
        lviStyle.Setters.Add(new Setter(BorderThicknessProperty, new Thickness(0)));
        lviStyle.Setters.Add(new Setter(MarginProperty, details ? new Thickness(6, 1, 6, 1) : new Thickness(4)));
        lviStyle.Setters.Add(new Setter(PaddingProperty, details ? new Thickness(6, 5, 6, 5) : new Thickness(8, 6, 8, 6)));
        lviStyle.Setters.Add(new Setter(HorizontalAlignmentProperty, HorizontalAlignment.Left));
        lviStyle.Setters.Add(new Setter(HorizontalContentAlignmentProperty, HorizontalAlignment.Left));
        lviStyle.Setters.Add(new Setter(VerticalContentAlignmentProperty, VerticalAlignment.Center));
        var lviTpl = new ControlTemplate(typeof(ListViewItem));
        var lviBd = new FrameworkElementFactory(typeof(Border));
        lviBd.Name = "rowBd";
        lviBd.SetValue(Border.BackgroundProperty, new TemplateBindingExtension(BackgroundProperty));
        lviBd.SetValue(Border.CornerRadiusProperty, new CornerRadius(7));
        lviBd.SetValue(Border.PaddingProperty, new TemplateBindingExtension(PaddingProperty));
        if (details) {
            var gvrp = new FrameworkElementFactory(typeof(GridViewRowPresenter));
            gvrp.SetValue(GridViewRowPresenter.VerticalAlignmentProperty, VerticalAlignment.Center);
            lviBd.AppendChild(gvrp);
        } else {
            var cp = new FrameworkElementFactory(typeof(ContentPresenter));
            cp.SetValue(ContentPresenter.VerticalAlignmentProperty, VerticalAlignment.Center);
            lviBd.AppendChild(cp);
        }
        lviTpl.VisualTree = lviBd;
        var lviHover = new Trigger { Property = IsMouseOverProperty, Value = true };
        lviHover.Setters.Add(new Setter(Border.BackgroundProperty, BrushOf(p.SurfaceHover), "rowBd"));
        var lviSel = new Trigger { Property = ListViewItem.IsSelectedProperty, Value = true };
        lviSel.Setters.Add(new Setter(Border.BackgroundProperty, BrushOf(p.PillSelected), "rowBd"));
        lviTpl.Triggers.Add(lviHover);
        lviTpl.Triggers.Add(lviSel);
        lviStyle.Setters.Add(new Setter(TemplateProperty, lviTpl));
        return lviStyle;
    }
}
