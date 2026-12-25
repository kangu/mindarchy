#include "theme.h"

#include <array>
#include <QDir>
#include <QFontDatabase>
#include <QHash>
#include <QResource>
#include <QFileInfo>
#include <QStandardPaths>
#include <cmath>

static void initializeThemeFonts() { Q_INIT_RESOURCE(fonts); }

namespace {
const QVector<MapTheme> &allThemes() {
    static const QVector<MapTheme> themes{
        {"beach-day", "Beach Day", "#faf9f6",
         {"#98a5cc", "#eaa36d", "#f3cb8d", "#90c8ad", "#61a8aa", "#d8ba83"}},
        {"holographic", "Holographic", "#f5f0ff",
         {"#aac1f5", "#c0eef1", "#d69bef", "#ece7b7", "#ccc7f3", "#f0bde0"}},
        {"retro", "Retro", "#f0ede5",
         {"#af355f", "#517659", "#6267a3", "#b2905a", "#8c5676", "#3f7187"}},
        {"arcade", "Arcade", "#2a1c38",
         {"#b86cc7", "#e36b73", "#ea9965", "#ecd06a", "#98ca63", "#64c6ec"}},
        {"lab", "Lab", "#111920",
         {"#3da995", "#7e8dde", "#ca9b56", "#bf7ba6", "#efb86f", "#92dcc7"}},
        {"canopy", "Canopy", "#f5f4eb",
         {"#47705a", "#6c7f4e", "#927344", "#497d7b", "#806785", "#a45f4d"}},
        {"atlas", "Atlas", "#f5f7fb",
         {"#4167a6", "#247f89", "#8264a0", "#bd7544", "#4f8063", "#ad5974"}},
        {"studio", "Studio", "#faf6ef",
         {"#b3634c", "#477a78", "#827043", "#74668c", "#567249", "#526b8d"}},
        {"nocturne", "Nocturne", "#111a2b",
         {"#8ab8ef", "#6bc8c0", "#b39be8", "#e8b976", "#91c792", "#e69aad"}},
        // A restrained collection: native sans typography, quiet surfaces and clear ink.
        {"porcelain", "Porcelain", "#F7F8FA",
         {"#52759A", "#4C807B", "#86709D", "#997848", "#AA6865", "#638066"},
         "Cool white · slate ink", "#273444", "#293E55", "#FFFFFF"},
        {"omarchy", "Omarchy · Tokyo Night", "#1A1B26",
         {"#9ECE6A", "#7AA2F7", "#BB9AF7", "#E0AF68", "#F7768E", "#0DB9D7"},
         "Terminal night · precise mono", "#C0CAF5", "#9ECE6A", "#1A1B26", true, "Omarchy"},
        {"sky", "Sky", "#F2F7FB",
         {"#467CA6", "#4A8789", "#797AAD", "#9A7950", "#A96F83", "#628269"},
         "Air blue · deep navy", "#263C50", "#D6E7F3", "#233E57"},
        {"starlight", "Starlight", "#FAF7F1",
         {"#987344", "#668078", "#80729D", "#547A99", "#A36863", "#7F8151"},
         "Warm ivory · bronze", "#403A32", "#EAE0CE", "#483B2B"},
        {"sage", "Sage", "#F4F7F3",
         {"#557C65", "#4B7E88", "#94794E", "#8B7494", "#A56D61", "#687CA0"},
         "Soft mineral · forest ink", "#2C3D34", "#345744", "#F7FAF4"},
        {"blush", "Blush", "#FCF6F5",
         {"#A46679", "#6E7C9E", "#598278", "#9A7A50", "#8B70A0", "#A76F59"},
         "Rose porcelain · plum ink", "#46343F", "#F1DDE2", "#583B4A"},
        {"graphite", "Graphite", "#20242B",
         {"#9AB7D8", "#93BFB7", "#B7A6CC", "#C8B18D", "#D0A2A0", "#A8BCA0"},
         "Charcoal · soft silver", "#E6E9EF", "#CFD9E6", "#26313E", true},
        // Space: the website's Lightspeed scene, then four worlds in the same light.
        {"lightspeed", "Lightspeed", "#05070C",
         {"#FFB43C", "#38CDB6", "#FF6F52", "#5BC0F2", "#B79CF0", "#D9C7A4"},
         "Open space · console amber", "#E6E8EA", "#FFB43C", "#07090D", true, "Space"},
        {"red-giant", "Red Giant", "#140A0A",
         {"#FF8A4C", "#F2C14E", "#F07A8C", "#D9A184", "#6FC2B4", "#B9A3E3"},
         "Ember dark · old starlight", "#F6E7DC", "#F9653F", "#1A0906", true, "Space"},
        {"nebula", "Nebula", "#120D26",
         {"#E58BD0", "#8FA6FF", "#66CFE0", "#F5B57A", "#B58CF5", "#8FD6A8"},
         "Violet dust · orchid glow", "#EDE8FA", "#D9C8FF", "#23124A", true, "Space"},
        {"aurora", "Aurora", "#04141A",
         {"#5FE0A6", "#5CC8E8", "#C9E06A", "#C79BF2", "#F29BB8", "#E3C27C"},
         "Polar night · green fire", "#DDF1EE", "#8FF0C4", "#04261D", true, "Space"},
        {"moonbase", "Moonbase", "#EDEFF3",
         {"#B4540F", "#0F7670", "#C03A2F", "#2768A8", "#6A4FA8", "#6E6A1F"},
         "Bright regolith · signal orange", "#1E2635", "#222B3C", "#FFC76B", false, "Space"},
        // Omarchy's own themes. Colors come from each theme's colors.toml; a few are nudged
        // toward black or white so every branch stays clear on the canvas.
        {"catppuccin", "Catppuccin", "#1E1E2E",
         {"#89B4FA", "#A6E3A1", "#F38BA8", "#F9E2AF", "#F5C2E7", "#CBA6F7"},
         "Mocha base · pastel blue", "#CDD6F4", "#89B4FA", "#1E1E2E", true, "Omarchy"},
        {"catppuccin-latte", "Catppuccin Latte", "#EFF1F5",
         {"#1E66F5", "#3F9D2A", "#D20F39", "#C07A19", "#C965AF", "#179299"},
         "Pale latte · clear blue", "#4C4F69", "#1E66F5", "#FFFFFF", false, "Omarchy"},
        {"ethereal", "Ethereal", "#060B1E",
         {"#7D82D9", "#92A593", "#ED5B5A", "#E9BB4F", "#C89DC1", "#EB8B54"},
         "Deep navy · peach ink", "#FFCEAD", "#7D82D9", "#060B1E", true, "Omarchy"},
        {"everforest", "Everforest", "#2D353B",
         {"#7FBBB3", "#E67E80", "#DBBC7F", "#D699B6", "#A7C080", "#E09D7F"},
         "Soft forest · muted sage", "#D3C6AA", "#7FBBB3", "#2D353B", true, "Omarchy"},
        {"flexoki-light", "Flexoki Light", "#FFFCF0",
         {"#205EA6", "#849738", "#D14D41", "#CE5D97", "#379F95", "#D0772B"},
         "Warm paper · ink blue", "#100F0F", "#205EA6", "#FFFCF0", false, "Omarchy"},
        {"gruvbox", "Gruvbox", "#282828",
         {"#7DAEA3", "#EA6962", "#D8A657", "#D3869B", "#A9B665", "#E1875C"},
         "Retro charcoal · faded teal", "#D4BE98", "#7DAEA3", "#282828", true, "Omarchy"},
        {"hackerman", "Hackerman", "#0B0C16",
         {"#82FB9C", "#86A7DF", "#7CF8F7", "#4FE88F", "#50F872", "#C4D2ED"},
         "Black terminal · mint green", "#DDF7FF", "#82FB9C", "#0B0C16", true, "Omarchy"},
        {"kanagawa", "Kanagawa", "#1F1F28",
         {"#DCD7BA", "#76946A", "#C34043", "#C0A36E", "#957FB8", "#C17158"},
         "Sumi ink · parchment", "#DCD7BA", "#DCD7BA", "#1F1F28", true, "Omarchy"},
        {"last-horizon", "Last Horizon", "#0C0B0C",
         {"#B59790", "#6B5E73", "#C4D8E2", "#87A9B0", "#FAFCFB", "#A5A0B6"},
         "Near black · dusty rose", "#FAFCFB", "#B59790", "#0C0B0C", true, "Omarchy"},
        {"lumon", "Lumon", "#16242D",
         {"#8BC9EB", "#5E95BC", "#B4E4F6", "#5E7083", "#F2FCFF", "#73A6CB"},
         "Cold navy · office blue", "#D6E2EE", "#8BC9EB", "#16242D", true, "Omarchy"},
        {"lupine", "Lupine", "#FAFAFA",
         {"#3264EB", "#4A2FD0", "#C900C4", "#8A4AD7", "#F42FF6", "#9980D7"},
         "Bright white · electric blue", "#212121", "#3264EB", "#FAFAFA", false, "Omarchy"},
        {"matte-black", "Matte Black", "#121212",
         {"#E68E0D", "#FFC107", "#D35F5F", "#BC2525", "#BEBEBE", "#EAEAEA"},
         "Matte black · amber", "#BEBEBE", "#E68E0D", "#121212", true, "Omarchy"},
        {"miasma", "Miasma", "#222222",
         {"#78824B", "#C9A554", "#B36D43", "#7A6B59", "#C2C2B0", "#8A8A7E"},
         "Dark earth · moss", "#C2C2B0", "#78824B", "#000000", true, "Omarchy"},
        {"nord", "Nord", "#2E3440",
         {"#81A1C1", "#A3BE8C", "#BF616A", "#D5967A", "#EBCB8B", "#B48EAD"},
         "Polar slate · frost blue", "#D8DEE9", "#81A1C1", "#2E3440", true, "Omarchy"},
        {"osaka-jade", "Osaka Jade", "#111C18",
         {"#509475", "#FF5345", "#D2689C", "#2DD5B7", "#DB9F9C", "#E5C736"},
         "Dark jade · neon rain", "#C1C497", "#509475", "#111C18", true, "Omarchy"},
        {"retro-82", "Retro 82", "#05182E",
         {"#FAA968", "#028391", "#F85525", "#8CBFB8", "#E97B3C", "#F6DCAC"},
         "Midnight blue · sunset orange", "#F6DCAC", "#FAA968", "#05182E", true, "Omarchy"},
        {"ristretto", "Ristretto", "#2C2525",
         {"#F38D70", "#ADDA78", "#A8A9EB", "#F9CC6C", "#85DACC", "#FD6883"},
         "Dark roast · coral", "#E6D9DB", "#F38D70", "#2C2525", true, "Omarchy"},
        {"rose-pine", "Rose Pine", "#FAF4ED",
         {"#56949F", "#286983", "#B4637A", "#BB7E2A", "#907AA9", "#6E6A86"},
         "Dawn paper · soft teal", "#575279", "#56949F", "#000000", false, "Omarchy"},
        {"solitude", "Solitude", "#101315",
         {"#798186", "#9FA5A9", "#D9DBDC", "#5D6366", "#DE6145", "#C9C2B4"},
         "Quiet graphite · steel", "#CACCCC", "#798186", "#101315", true, "Omarchy"},
        {"vantablack", "Vantablack", "#000000",
         {"#8D8D8D", "#B6B6B6", "#CECECE", "#FFFFFF", "#7A7A7A", "#A4A4A4"},
         "Pure black · greys", "#FFFFFF", "#8D8D8D", "#000000", true, "Omarchy"},
        {"white", "White", "#FFFFFF",
         {"#6E6E6E", "#3A3A3A", "#1A1A1A", "#2A2A2A", "#4A4A4A", "#000000"},
         "Pure white · greys", "#000000", "#6E6E6E", "#FFFFFF", false, "Omarchy"},
        {"jade-horse", "Jade Horse", "#142620",
         {"#8BCBB1", "#D88D91", "#B7A1C8", "#C5CC91", "#D2AB8D", "#96B7D0"},
         "Deep green · pale jade", "#DFEDE5", "#8BCBB1", "#142620", true, "Omarchy"},
        {"starship", "Starship", "#1C1C1E",
         {"#FF9F0A", "#FF5F4A", "#FF8FA3", "#A6DCEF", "#8FB8DE", "#FFC27A"},
         "Launch black · bright orange", "#F5F5F7", "#FF9F0A", "#1C1C1E", true, "Omarchy"},
        // Match the website's appearance examples, including its dark-mode accents.
        {"paper", "Paper", "#fbfaf6", {"#3e6b50", "#9c492d", "#375d80"}},
        {"forest", "Forest", "#203b32", {"#cbe2b5", "#f5b399", "#b7d8fb"}},
        {"midnight", "Midnight", "#253443", {"#c4d8f0", "#f5b399", "#b7d8fb"}},
    };
    return themes;
}
QColor transparent() { return QColor(0, 0, 0, 0); }
QColor branchColor(const MapTheme &theme, int branchIndex) {
    const int size = theme.palette.size();
    return theme.palette[size ? ((branchIndex % size) + size) % size : 0];
}
} // namespace

namespace Themes {
bool omarchyInstallation(const QStringList &roots) {
    for(const auto &root:roots) {
        if(root.isEmpty()) continue;
        if(QFileInfo::exists(root+"/bin/omarchy-theme-set") ||
           QFileInfo::exists(root+"/current/theme/colors.toml")) return true;
    }
    return false;
}
QString defaultId() {
#ifdef Q_OS_LINUX
    const auto configuredState=qEnvironmentVariable("XDG_STATE_HOME");
    const auto state=configuredState.isEmpty() ? QDir::homePath()+"/.local/state" : configuredState;
    if(omarchyInstallation({qEnvironmentVariable("OMARCHY_PATH"),
            QStringLiteral("/usr/share/omarchy"),QDir::homePath()+"/.local/share/omarchy",
            state+"/omarchy",
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)+"/omarchy"}))
        return QStringLiteral("omarchy");
#endif
    return DefaultId;
}

QString fontFamily(const QString &themeId) {
    static const QHash<QString,QString> directories{
        {"omarchy","jetbrainsmono"},{"porcelain","inter"},{"sky","manrope"},{"starlight","lora"},{"sage","sourcesans3"},
        {"blush","dmsans"},{"graphite","ibmplexsans"},{"beach-day","nunitosans"},
        {"holographic","spacegrotesk"},{"retro","archivo"},{"arcade","spacemono"},
        {"lab","ibmplexmono"},{"canopy","literata"},{"atlas","publicsans"},
        {"studio","sourceserif4"},{"nocturne","plusjakartasans"},{"paper","newsreader"},
        {"forest","lato"},{"midnight","outfit"},{"lightspeed","barlow"},{"red-giant","redhattext"},
        {"nebula","sora"},{"aurora","exo2"},{"moonbase","titilliumweb"}};
    static const QHash<QString,QString> families=[] {
        initializeThemeFonts(); QHash<QString,QString> loaded;
        const QDir root(":/assets/fonts");
        for(const auto &folder:root.entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
            const QDir directory(root.filePath(folder));
            for(const auto &file:directory.entryList({"*.ttf"},QDir::Files)) {
                const int id=QFontDatabase::addApplicationFont(directory.filePath(file));
                const auto names=QFontDatabase::applicationFontFamilies(id);
                if(!names.isEmpty()) loaded[folder]=names.first();
            }
        }
        return loaded;
    }();
    // Omarchy sets every theme in the same mono, so its whole family shares one here too.
    const QString fallback=get(themeId).collection=="Omarchy" ? "jetbrainsmono" : "inter";
    return families.value(directories.value(themeId,fallback),QStringLiteral("Helvetica Neue"));
}

qreal contrastRatio(QColor a,QColor b) {
    auto luminance=[](QColor c) {
        auto linear=[](qreal v) { return v<=.04045 ? v/12.92 : std::pow((v+.055)/1.055,2.4); };
        return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
    };
    const qreal x=luminance(a),y=luminance(b);
    return (std::max(x,y)+.05)/(std::min(x,y)+.05);
}
QColor contrastInk(QColor background) {
    return contrastRatio(background,Qt::white)>=contrastRatio(background,Qt::black) ? QColor(Qt::white) : QColor(Qt::black);
}

const MapTheme &get(const QString &id) {
    for (const auto &theme : allThemes())
        if (theme.id == id)
            return theme;
    return get(QStringLiteral("lab"));
}
bool contains(const QString &id) {
    for (const auto &theme : allThemes())
        if (theme.id == id)
            return true;
    return false;
}
QVariantMap layoutRecipe(const QString &id) {
    if(id=="canopy") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Rounded"},{"name","Open brainstorm"},{"purpose","Explore ideas with breathing room"}};
    if(id=="atlas") return {{"layout","Vertical"},{"spacing","Wide"},{"branchStyle","Angular"},{"name","Hierarchy"},{"purpose","Show teams, systems and dependencies"}};
    if(id=="studio") return {{"layout","Compact"},{"spacing","Standard"},{"branchStyle","Angular"},{"name","Reading outline"},{"purpose","Scan notes and plans in order"}};
    if(id=="nocturne") return {{"layout","Horizontal"},{"spacing","Standard"},{"branchStyle","Rounded"},{"name","Focused planning"},{"purpose","Plan with clear branches on a dark canvas"}};
    // Each space theme brings the connection that suits it. The five otherwise share one direction.
    if(id=="lightspeed") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Light beam"},{"name","Light beams"},{"purpose","Follow every thought from its source"}};
    if(id=="red-giant") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Orbit"},{"name","Old system"},{"purpose","See which topics hold more beneath them"}};
    if(id=="nebula") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Orbit"},{"name","Drifting worlds"},{"purpose","Explore ideas with breathing room"}};
    if(id=="aurora") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Light beam"},{"name","Polar lights"},{"purpose","Trace a few strong lines of thought"}};
    if(id=="moonbase") return {{"layout","Horizontal"},{"spacing","Wide"},{"branchStyle","Flight path"},{"name","Flight plan"},{"purpose","Plan the route from one step to the next"}};
    return {};
}
static QString collectionOf(const MapTheme &theme) {
    return !theme.collection.isEmpty() ? theme.collection : theme.ink.isValid() ? QStringLiteral("Refined") : QStringLiteral("Classic");
}
QVariantList catalog(QString defaultTheme) {
    QVariantList result;
    for (const auto &theme : allThemes()) {
        QVariantList palette;
        for (const QColor &color : theme.palette)
            palette.append(color);
        auto previewStyle=[](const NodeAppearance &a) {
            return QVariantMap{{"fill",a.fill},{"border",a.border},{"text",a.text},{"branch",a.branch},
                               {"shape",int(a.shape)},{"borderWidth",a.borderWidth},{"taskAccent",a.task.accent},{"taskRadius",a.task.cornerRadius},{"taskCheckWidth",a.task.checkWidth},{"taskProgressWidth",a.task.progressWidth}};
        };
        QVariantList previewBranches, previewLeaves;
        for(int i=0;i<3;++i) {
            previewBranches.append(previewStyle(appearance(theme.id,1,i)));
            previewLeaves.append(previewStyle(appearance(theme.id,2,i)));
        }
        result.append(QVariantMap{{"id", theme.id},
                                  {"name", theme.name}, {"description",theme.description}, {"fontFamily",fontFamily(theme.id)}, {"refined",theme.ink.isValid()}, {"collection",collectionOf(theme)}, {"isDefault",theme.id==defaultTheme},
                                  {"canvas", theme.canvas},
                                  {"palette", palette}, {"recipe",layoutRecipe(theme.id)},
                                  {"previewRoot",previewStyle(appearance(theme.id,0,0))},
                                  {"previewBranches",previewBranches},{"previewLeaves",previewLeaves}});
    }
    // Put the new collection first without changing stable theme IDs.
    QVariantList ordered;
    for(const auto &entry:result) if(entry.toMap()["refined"].toBool()) ordered.append(entry);
    for(const auto &entry:result) if(!entry.toMap()["refined"].toBool()) ordered.append(entry);
    // The platform default leads; Porcelain and Omarchy remain the first pair.
    if(defaultTheme=="omarchy") {
        for(qsizetype i=0;i<ordered.size();++i)
            if(ordered[i].toMap()["id"].toString()==defaultTheme) {
                ordered.prepend(ordered.takeAt(i)); break;
            }
    }
    return ordered;
}
static NodeAppearance baseAppearance(const QString &themeId, int depth, int branchIndex) {
    const MapTheme &theme = get(themeId);
    const QColor color = branchColor(theme, branchIndex);
    auto tint=[](QColor foreground,QColor background,qreal amount) {
        return QColor::fromRgbF(foreground.redF()*amount+background.redF()*(1-amount),
                                foreground.greenF()*amount+background.greenF()*(1-amount),
                                foreground.blueF()*amount+background.blueF()*(1-amount));
    };
    if(theme.collection=="Omarchy") {
        if(depth==0) return {theme.rootFill,theme.rootFill,theme.rootText,color,NodeShape::Rounded,0,8,
                            Qt::SolidLine,Qt::SolidLine,1.5};
        if(depth==1) return {tint(color,theme.canvas,.10),color,theme.ink,color,
                            NodeShape::Rounded,1.5,5,Qt::SolidLine,Qt::SolidLine,1.5};
        return {transparent(),color,theme.ink,color,NodeShape::Underline,1.5,0,
                Qt::SolidLine,Qt::SolidLine,1.5};
    }
    struct Hull { QString id; NodeShape root; qreal rootRadius; NodeShape topic; qreal topicRadius, tint; };
    static const QVector<Hull> hulls{
        {"lightspeed",NodeShape::Pill,24,NodeShape::Rounded,5,.14},
        {"red-giant",NodeShape::Pill,24,NodeShape::Pill,24,.15},
        {"nebula",NodeShape::Rounded,18,NodeShape::Rounded,14,.16},
        {"aurora",NodeShape::Pill,24,NodeShape::Rounded,11,.13},
        {"moonbase",NodeShape::Octagon,0,NodeShape::Octagon,0,.09},
    };
    for(const auto &hull:hulls) if(hull.id==themeId) {
        if(depth==0) return {theme.rootFill,theme.rootFill,theme.rootText,color,hull.root,0,hull.rootRadius,
                            Qt::SolidLine,Qt::SolidLine,1.5};
        if(depth==1) return {tint(color,theme.canvas,hull.tint),color,theme.ink,color,hull.topic,1.5,hull.topicRadius,
                            Qt::SolidLine,Qt::SolidLine,1.5};
        return {transparent(),color,theme.ink,color,NodeShape::Underline,1.5,0,
                Qt::SolidLine,Qt::SolidLine,1.5};
    }
    if(theme.ink.isValid()) {
        if(depth==0) return {theme.rootFill,theme.rootFill,theme.rootText,color,NodeShape::Rounded,0,16,
                            Qt::SolidLine,Qt::SolidLine,1.5};
        if(depth==1) return {tint(color,theme.canvas,theme.dark ? .13 : .08),color,theme.ink,color,
                            NodeShape::Rounded,1.5,11,Qt::SolidLine,Qt::SolidLine,1.5};
        return {transparent(),color,theme.ink,color,NodeShape::Underline,1.5,0,
                Qt::SolidLine,Qt::SolidLine,1.5};
    }
    if (theme.id == "paper" || theme.id == "forest" || theme.id == "midnight") {
        // The website keeps the same quiet outlined style at every depth.
        return {theme.canvas, color, color, color, NodeShape::Rounded, 1.5, 11,
                Qt::SolidLine, Qt::SolidLine, 1.5};
    }
    if(theme.id=="canopy") {
        if(depth==0) return {"#29483a","#29483a","#fffdf1",color,NodeShape::Pill,0,24};
        if(depth==1) return {tint(color,theme.canvas,.15),color,"#26362e",color,NodeShape::Rounded,1.5,14};
        return {transparent(),color,"#26362e",color,NodeShape::Underline,1.5,0};
    }
    if(theme.id=="atlas") {
        if(depth==0) return {"#243654","#243654","#ffffff",color,NodeShape::Rectangle,0,0};
        return {depth==1 ? tint(color,theme.canvas,.16) : QColor("#ffffff"),color,"#243249",color,NodeShape::Rectangle,1.5,0};
    }
    if(theme.id=="studio") {
        if(depth==0) return {"#ede2d3","#876e55","#352d27",color,NodeShape::Rounded,1,8};
        if(depth==1) return {tint(color,theme.canvas,.12),color,"#352d27",color,NodeShape::Rounded,1,6};
        return {transparent(),color,"#352d27",color,NodeShape::Embedded,0,0};
    }
    if(theme.id=="nocturne") {
        if(depth==0) return {"#c1d8ff","#c1d8ff","#111d33",color,NodeShape::Pill,0,24};
        if(depth==1) return {tint(color,theme.canvas,.17),color,"#edf2f7",color,NodeShape::Rounded,1.5,10};
        return {transparent(),color,"#edf2f7",color,NodeShape::Underline,1.5,0};
    }
    if (theme.id == "beach-day") {
        if (depth == 0)
            return {"#f3ddb4", "#473c32", "#302a25", color, NodeShape::Rounded, 1.5, 14};
        if (depth == 1)
            return {"#ffffff", color, "#302a25", color, NodeShape::Rounded, 2, 12};
        return {transparent(), color, "#302a25", color, NodeShape::Underline, 2, 0};
    }
    if (theme.id == "holographic") {
        if (depth == 0)
            return {"#f3cdf3", "#19151b", "#19151b", "#19151b", NodeShape::Rectangle, 2, 0};
        const NodeShape shape = depth == 1   ? NodeShape::Rectangle
                                : depth == 2 ? NodeShape::Pill
                                             : NodeShape::Hexagon;
        return {color, "#19151b", "#19151b", "#19151b", shape, 2, shape == NodeShape::Pill ? 24.0 : 0.0};
    }
    if (theme.id == "retro") {
        if (depth == 0)
            return {"#32345f", "#32345f", "#fff2d0", color, NodeShape::Hexagon, 2, 0};
        if (depth == 1)
            return {color, color.darker(140), branchIndex % theme.palette.size() == 3 ? QColor("#282332") : QColor("#fff2d0"), color, NodeShape::Rectangle, 2, 0};
        return {theme.canvas, color, "#302d3d", color, NodeShape::Rounded, 2, 10};
    }
    if (theme.id == "arcade") {
        if (depth == 0)
            return {"#81364e", "#d87b8d", "#fff2d0", color, NodeShape::Scalloped, 2, 12};
        if (depth == 1)
            return {color.lighter(135), color.darker(125), "#2a1c38", color, NodeShape::Pill, 2, 24};
        if (depth == 2)
            return {color.lighter(135), color.darker(125), "#2a1c38", color, NodeShape::Rounded, 2, 10};
        return {transparent(), color, "#fff2d0", color, NodeShape::Underline, 2, 0};
    }
    return {color.darker(depth == 0 ? 300 : 260), color, "#e9eff4", color,
            NodeShape::Rounded, 2, 10};
}
TaskAppearance taskAppearance(const QString &themeId,QColor background) {
    struct Treatment { QString id; QColor light,dark; qreal radius,check,ring,track; };
    static const QVector<Treatment> treatments{
        {"porcelain","#147D64","#82DDB9",2.8,2.8,2.4,.18},
        {"sky","#2876A2","#91CFF1",3,2.7,2.3,.18},
        {"starlight","#8B692E","#E2C48B",2,2.6,2.2,.22},
        {"sage","#39754F","#A0D7AC",3,2.9,2.6,.20},
        {"blush","#A34F73","#E8AEC8",3,2.7,2.3,.18},
        {"omarchy","#426924","#9ECE6A",1.5,2.8,2.5,.22},
        {"graphite","#4F7094","#A7C7EC",2.5,2.9,2.6,.24},
        {"lightspeed","#14533F","#4FE3B0",1.5,2.8,2.5,.24},
        {"red-giant","#4A0F0A","#FFD27A",3,2.8,2.5,.24},
        {"nebula","#5B2A8C","#9BE8D8",3,2.7,2.4,.24},
        {"aurora","#0A5A40","#B6F26B",2.5,2.8,2.5,.24},
        {"moonbase","#0B6B52","#7FE0B8",1.5,2.8,2.5,.20},
        {"catppuccin","#425B40","#A6E3A1",1.5,2.8,2.5,.22},
        {"catppuccin-latte","#368624","#C2E1BB",1.5,2.8,2.5,.22},
        {"ethereal","#323832","#92A593",1.5,2.8,2.5,.22},
        {"everforest","#4D583B","#A7C080",1.5,2.8,2.5,.22},
        {"flexoki-light","#748431","#B7C288",1.5,2.8,2.5,.22},
        {"gruvbox","#4A502C","#A9B665",1.5,2.8,2.5,.22},
        {"hackerman","#2E8753","#4FE88F",1.5,2.8,2.5,.22},
        {"kanagawa","#5E7655","#76946A",1.5,2.8,2.5,.22},
        {"last-horizon","#3B4A4D","#87A9B0",1.5,2.8,2.5,.22},
        {"lumon","#406580","#5E95BC",1.5,2.8,2.5,.22},
        {"lupine","#4A2FD0","#D7D1F5",1.5,2.8,2.5,.22},
        {"matte-black","#5C4503","#FFC107",1.5,2.8,2.5,.22},
        {"miasma","#202E20","#658C65",1.5,2.8,2.5,.22},
        {"nord","#3E4835","#A3BE8C",1.5,2.8,2.5,.22},
        {"osaka-jade","#1E3926","#549E6A",1.5,2.8,2.5,.22},
        {"retro-82","#026671","#078593",1.5,2.8,2.5,.22},
        {"ristretto","#42532E","#ADDA78",1.5,2.8,2.5,.22},
        {"rose-pine","#163B49","#286983",1.5,2.8,2.5,.22},
        {"solitude","#2D2E2F","#9FA5A9",1.5,2.8,2.5,.22},
        {"vantablack","#3A3A3A","#B6B6B6",1.5,2.8,2.5,.22},
        {"white","#3A3A3A","#D4D4D4",1.5,2.8,2.5,.22},
        {"jade-horse","#456558","#8BCBB1",1.5,2.8,2.5,.22},
        {"starship","#7A4C05","#FF9F0A",1.5,2.8,2.5,.22},
    };
    TaskAppearance style;
    QColor light("#087F5B"),dark("#82E2B7");
    for(const auto &t:treatments) if(t.id==themeId) {
        light=t.light; dark=t.dark; style.cornerRadius=t.radius; style.checkWidth=t.check;
        style.progressWidth=t.ring; style.trackOpacity=t.track; break;
    }
    style.accent=contrastRatio(background,light)>=contrastRatio(background,dark) ? light : dark;
    return style;
}
NodeAppearance appearance(const QString &themeId,int depth,int branchIndex) {
    auto style=baseAppearance(themeId,depth,branchIndex);
    style.fontFamily=fontFamily(themeId);
    style.task=taskAppearance(themeId,style.fill.alpha() ? style.fill : get(themeId).canvas);
    return style;
}
} // namespace Themes
