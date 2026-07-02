#include <SFML/Graphics.hpp>
#include <SFML/System/Clock.hpp>
#include <optional>
#include <iostream>
#include <string>
#include <queue>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <ctime>
#include <unordered_map>
#include <limits>
#include <algorithm>
#include <cmath>

using namespace std;

// ============================================================
// BACKEND
// ============================================================
namespace Backend {

    // ------------------ Disaster Models ------------------
    enum class DisasterType { Fire, Flood, Earthquake, Accident };

    inline string typeToString(DisasterType t) {
        switch (t) {
            case DisasterType::Fire:       return "Fire";
            case DisasterType::Flood:      return "Flood";
            case DisasterType::Earthquake: return "Earthquake";
            case DisasterType::Accident:   return "Accident";
        }
        return "Unknown";
    }

    struct Disaster {
        int id{};
        DisasterType type{};
        int locationNode{};   // index into g_nodes
        int severity{};       // 1..10
        int urgency{};        // 1..100
        int reportedAtSec{};  // timestamp

        int score() const { return severity * 1000 + urgency; }
    };

    struct CompareDisaster {
        bool operator()(const Disaster& a, const Disaster& b) const {
            return a.score() < b.score(); // max-heap by score
        }
    };

    static priority_queue<Disaster, vector<Disaster>, CompareDisaster> g_pq;
    static int g_nextID = 1;

    static sf::Clock g_incomingClock;
    static float g_intervalSec = 3.0f;

    // ------------------ Graph Models ------------------
    vector<string> g_nodes;                                // nodeId -> name
    unordered_map<string, int> g_id;                       // name -> nodeId
    vector<vector<pair<int,int>>> g_adj;                   // adj[u] = {(v, minutes), ...}

    struct Edge {
        int u;
        int v;
        int w;            // minutes
        bool blocked;
        string aName;
        string bName;
    };

    static vector<Edge> g_edges;

    static void addNode(const string& name) {
        g_id[name] = (int)g_nodes.size();
        g_nodes.push_back(name);
    }

    static void addEdgeByName(const string& a, const string& b, int minutes) {
        int u = g_id[a], v = g_id[b];
        Edge e;
        e.u = u; e.v = v; e.w = minutes; e.blocked = false;
        e.aName = a; e.bName = b;
        g_edges.push_back(e);
    }

    static void rebuildAdjFromEdges() {
        g_adj.assign(g_nodes.size(), {});
        for (const auto& e : g_edges) {
            if (e.blocked) continue;
            g_adj[e.u].push_back({e.v, e.w});
            g_adj[e.v].push_back({e.u, e.w});
        }
    }

    void buildNorthernAreasGraph() {
        g_nodes.clear();
        g_id.clear();
        g_adj.clear();
        g_edges.clear();

        // ---- Nodes (Swat + Gateway + KKH + GB) ----
        addNode("Mingora");
        addNode("SwatRiverPoint");   // incident hotspot abstraction
        addNode("KhwazaKhela");
        addNode("Bahrain");
        addNode("Kalam");

        addNode("Mansehra");
        addNode("Besham");
        addNode("Dasu");
        addNode("LotarSegment");     // landslide-prone segment marker
        addNode("Chilas");
        addNode("Jaglot");

        addNode("Gilgit");
        addNode("Danyor");
        addNode("Hunza");
        addNode("Gulmit");
        addNode("Sost");

        // ---- Swat belt edges (minutes) ----
        addEdgeByName("Mingora","SwatRiverPoint",8);
        addEdgeByName("Mingora","KhwazaKhela",25);
        addEdgeByName("SwatRiverPoint","KhwazaKhela",20);
        addEdgeByName("KhwazaKhela","Bahrain",30);
        addEdgeByName("Bahrain","Kalam",35);

        // ---- Gateway -> KKH ----
        addEdgeByName("Mingora","Mansehra",150);
        addEdgeByName("Mansehra","Besham",95);

        // ---- KKH corridor ----
        addEdgeByName("Besham","Dasu",90);
        addEdgeByName("Dasu","LotarSegment",35);
        addEdgeByName("LotarSegment","Chilas",140);
        addEdgeByName("Chilas","Jaglot",50);
        addEdgeByName("Jaglot","Gilgit",45);

        // ---- GB internal ----
        addEdgeByName("Gilgit","Danyor",12);
        addEdgeByName("Danyor","Hunza",70);
        addEdgeByName("Hunza","Gulmit",45);
        addEdgeByName("Gulmit","Sost",55);

        rebuildAdjFromEdges();
    }

    // ------------------ Dijkstra ------------------
    static pair<int, vector<int>> dijkstraPath(int src, int dst) {
        const int INF = numeric_limits<int>::max() / 4;
        vector<int> dist(g_nodes.size(), INF);
        vector<int> parent(g_nodes.size(), -1);

        using P = pair<int,int>; 
        priority_queue<P, vector<P>, greater<P>> pq;

        dist[src] = 0;
        pq.push({0, src});

        while (!pq.empty()) {
            auto [d,u] = pq.top(); pq.pop();
            if (d != dist[u]) continue;
            if (u == dst) break;

            for (auto [v,w] : g_adj[u]) {
                if (dist[u] + w < dist[v]) {
                    dist[v] = dist[u] + w;
                    parent[v] = u;
                    pq.push({dist[v], v});
                }
            }
        }

        if (dst < 0 || dst >= (int)g_nodes.size() || dist[dst] >= INF) return {INF, {}};

        vector<int> path;
        for (int cur = dst; cur != -1; cur = parent[cur]) path.push_back(cur);
        reverse(path.begin(), path.end());
        return {dist[dst], path};
    }

    // ------------------ Resources ------------------
    struct Resource {
        int id{};
        string type;    // Ambulance / Rescue Team / Fire Truck
        int baseNode{};
        bool available{true};
    };

    static vector<Resource> g_resources;
    static string g_lastAction; // used to show feedback in UI

    static void seedResources() {
        g_resources.clear();
        // Bases across Swat + Gateway + KKH + GB
        g_resources.push_back({1, "Ambulance",   g_id["Mingora"], true});
        g_resources.push_back({2, "Rescue Team", g_id["KhwazaKhela"], true});
        g_resources.push_back({3, "Fire Truck",  g_id["Mansehra"], true});
        g_resources.push_back({4, "Rescue Team", g_id["Gilgit"], true});
        g_resources.push_back({5, "Ambulance",   g_id["Chilas"], true});
    }

    // Greedy: choose available resource with minimum travel time to the chosen disaster node
    static pair<int,int> pickBestResourceIndexForNode(int dstNode) {
        const int INF = numeric_limits<int>::max() / 4;
        int bestIdx = -1;
        int bestTime = INF;

        for (int i = 0; i < (int)g_resources.size(); i++) {
            if (!g_resources[i].available) continue;
            int src = g_resources[i].baseNode;
            auto [mins, path] = dijkstraPath(src, dstNode);
            if (!path.empty() && mins < bestTime) {
                bestTime = mins;
                bestIdx = i;
            }
        }
        return {bestIdx, bestTime};
    }

    // ------------------ System Init / Incoming ------------------
    void initializeSystem() {
        srand((unsigned)time(nullptr));
        buildNorthernAreasGraph();
        seedResources();
        g_lastAction.clear();

        // Seed some initial disasters
        for (int i = 0; i < 3; i++) {
            Disaster d;
            d.id = g_nextID++;
            d.type = (DisasterType)(rand() % 4);
            d.locationNode = rand() % (int)g_nodes.size();
            d.severity = 1 + (rand() % 10);
            d.urgency  = 1 + (rand() % 100);
            d.reportedAtSec = 0;
            g_pq.push(d);
        }
    }

    void updateIncomingDisasters(int nowSec) {
        if (g_incomingClock.getElapsedTime().asSeconds() >= g_intervalSec) {
            Disaster d;
            d.id = g_nextID++;
            d.type = (DisasterType)(rand() % 4);
            d.locationNode = rand() % (int)g_nodes.size();
            d.severity = 1 + (rand() % 10);
            d.urgency  = 1 + (rand() % 100);
            d.reportedAtSec = nowSec;

            g_pq.push(d);
            g_incomingClock.restart();
        }
    }

    // ------------------ Alerts Tab String ------------------
    string getTopKDisastersString(int k) {
        ostringstream out;
        out << "INCOMING DISASTER ALERTS (Auto Feed)\n";
        out << "Priority = Severity*1000 + Urgency\n\n";

        if (g_pq.empty()) {
            out << "No disasters yet.\n";
            return out.str();
        }

        auto copy = g_pq;
        for (int i = 0; i < k && !copy.empty(); i++) {
            Disaster d = copy.top(); copy.pop();
            out << (i + 1) << ") "
                << "ID#" << d.id << " " << typeToString(d.type)
                << " | Site=" << g_nodes[d.locationNode]
                << " | Sev=" << d.severity
                << " Urg=" << d.urgency
                << " | Score=" << d.score()
                << " | t=" << d.reportedAtSec << "s"
                << "\n";
        }

        out << "\nKeys: [X] remove top disaster (resolve)  |  [D] dispatch resources to TOP\n";
        if (!g_lastAction.empty()) out << "\nLast Action:\n" << g_lastAction << "\n";
        return out.str();
    }

    // Remove top disaster (as if resolved/cancelled)
    bool popTopDisaster(string& msg) {
        if (g_pq.empty()) { msg = "No disasters to remove."; return false; }
        Disaster d = g_pq.top(); g_pq.pop();
        ostringstream out;
        out << "Removed top disaster: ID#" << d.id << " " << typeToString(d.type)
            << " at " << g_nodes[d.locationNode] << " (Score " << d.score() << ")";
        msg = out.str();
        g_lastAction = msg;
        return true;
    }

    // ------------------ Routes Tab String ------------------
    string getRouteToTopDisasterString() {
        ostringstream out;

        if (g_pq.empty()) {
            out << "No disasters available.\n";
            return out.str();
        }
        if (g_nodes.empty()) {
            out << "Graph not built.\n";
            return out.str();
        }

        Disaster top = g_pq.top();

        int mingora = g_id["Mingora"];
        int gilgit  = g_id["Gilgit"];
        int besham  = g_id["Besham"];
        int base = (top.locationNode >= besham) ? gilgit : mingora;

        int dst = top.locationNode;

        out << "ROUTE PLANNER (Dijkstra)\n\n";
        out << "Top Disaster: ID#" << top.id << " " << typeToString(top.type)
            << " | Site=" << g_nodes[dst]
            << " | Sev=" << top.severity
            << " Urg=" << top.urgency
            << " | Score=" << top.score() << "\n\n";

        out << "Base: " << g_nodes[base] << "\n";
        out << "To:   " << g_nodes[dst]  << "\n\n";

        auto [mins, path] = dijkstraPath(base, dst);
        if (path.empty()) {
            out << "UNREACHABLE (no path with current road status)\n";
            return out.str();
        }

        out << "ETA: " << mins << " minutes\n";
        out << "Path:\n";
        for (int node : path) out << " - " << g_nodes[node] << "\n";

        return out.str();
    }

    // ------------------ Resources Tab String ------------------
    string getResourcesString() {
        ostringstream out;
        out << "RESOURCES\n\n";
        for (const auto& r : g_resources) {
            out << "ID#" << r.id << " | " << r.type
                << " | Base=" << g_nodes[r.baseNode]
                << " | " << (r.available ? "AVAILABLE" : "BUSY")
                << "\n";
        }
        out << "\nKeys: [D] dispatch to TOP disaster  |  [R] reset all to AVAILABLE\n";
        if (!g_lastAction.empty()) out << "\nLast Action:\n" << g_lastAction << "\n";
        return out.str();
    }

    void resetResources() {
        for (auto& r : g_resources) r.available = true;
        g_lastAction = "Resources reset: all resources set to AVAILABLE.";
    }

    // ------------------ Dispatch Plan Tab String ------------------
    string getDispatchPlanString() {
        ostringstream out;

        if (g_pq.empty()) {
            out << "No disasters available.\n";
            return out.str();
        }

        Disaster top = g_pq.top();
        int dst = top.locationNode;

        out << "DISPATCH PLAN (Greedy + Dijkstra)\n\n";
        out << "Top Disaster: ID#" << top.id << " " << typeToString(top.type)
            << " | Site=" << g_nodes[dst]
            << " | Sev=" << top.severity
            << " Urg=" << top.urgency
            << " | Score=" << top.score() << "\n\n";

        auto [bestIdx, bestTime] = pickBestResourceIndexForNode(dst);
        if (bestIdx < 0) {
            out << "No available resource can reach this site.\n";
            return out.str();
        }

        const auto& res = g_resources[bestIdx];
        out << "Selected Resource: ID#" << res.id << " (" << res.type << ")\n";
        out << "From Base: " << g_nodes[res.baseNode] << "\n";
        out << "ETA: " << bestTime << " minutes\n\n";

        auto [mins, path] = dijkstraPath(res.baseNode, dst);
        if (path.empty()) {
            out << "UNREACHABLE (no path)\n";
            return out.str();
        }

        out << "Path:\n";
        for (int node : path) out << " - " << g_nodes[node] << "\n";

        out << "\nKey: [D] execute dispatch now\n";
        if (!g_lastAction.empty()) out << "\nLast Action:\n" << g_lastAction << "\n";
        return out.str();
    }

    // Execute dispatch: allocate best resource and remove top disaster
    string dispatchToTopDisaster() {
        ostringstream out;

        if (g_pq.empty()) {
            out << "No disasters to dispatch.\n";
            g_lastAction = out.str();
            return g_lastAction;
        }

        Disaster top = g_pq.top();
        int dst = top.locationNode;

        auto [bestIdx, bestTime] = pickBestResourceIndexForNode(dst);
        if (bestIdx < 0 || bestTime >= numeric_limits<int>::max()/4) {
            out << "Dispatch FAILED: No available resource can reach the site.\n";
            g_lastAction = out.str();
            return g_lastAction;
        }

        // allocate resource + remove disaster
        Resource& res = g_resources[bestIdx];
        res.available = false;
        g_pq.pop();

        out << "DISPATCH SUCCESSFUL\n\n";
        out << "Disaster: ID#" << top.id << " " << typeToString(top.type)
            << " at " << g_nodes[dst]
            << " (Score " << top.score() << ")\n";
        out << "Resource: ID#" << res.id << " (" << res.type << ") from " << g_nodes[res.baseNode] << "\n";
        out << "ETA: " << bestTime << " minutes\n";

        g_lastAction = out.str();
        return g_lastAction;
    }

    // ------------------ Road Control ------------------
    bool toggleEdge(int idx, string& msg) {
        if (idx < 0 || idx >= (int)g_edges.size()) {
            msg = "Invalid road index.";
            return false;
        }
        g_edges[idx].blocked = !g_edges[idx].blocked;
        rebuildAdjFromEdges();

        ostringstream out;
        out << "Road " << idx << " toggled: "
            << g_edges[idx].aName << " <-> " << g_edges[idx].bName
            << " | " << (g_edges[idx].blocked ? "BLOCKED" : "OPEN");
        msg = out.str();
        g_lastAction = msg;
        return true;
    }

    string getRoadControlString(int page = 0, int perPage = 8) {
        ostringstream out;
        out << "ROAD CONTROL (Block/Unblock)\n\n";
        out << "Toggle a road: Press number keys 1.." << perPage << " for the visible list.\n";
        out << "Use [N] next page, [P] previous page. Roads update routing instantly.\n\n";

        int total = (int)g_edges.size();
        int pages = max(1, (total + perPage - 1) / perPage);
        page = max(0, min(page, pages - 1));

        out << "Page " << (page + 1) << " / " << pages << "\n\n";

        int start = page * perPage;
        int end = min(total, start + perPage);

        for (int i = start; i < end; i++) {
            int localIdx = i - start + 1; // 1..perPage for keys
            const auto& e = g_edges[i];
            out << localIdx << ") [" << i << "] "
                << e.aName << " <-> " << e.bName
                << " (" << e.w << "m) : "
                << (e.blocked ? "BLOCKED" : "OPEN")
                << "\n";
        }

        if (!g_lastAction.empty()) out << "\nLast Action:\n" << g_lastAction << "\n";
        return out.str();
    }

} // namespace Backend


// ============================================================
// UI UTILS (SFML 3 style)
// ============================================================
static bool hit(const sf::FloatRect& r, const sf::Vector2f& p) { return r.contains(p); }

static sf::Text makeText(const sf::Font& font, const std::string& s, unsigned size, sf::Color c) {
    sf::Text t(font);
    t.setString(s);
    t.setCharacterSize(size);
    t.setFillColor(c);
    return t;
}

static void centerX(sf::Text& t, float cx, float y) {
    auto b = t.getLocalBounds();
    t.setOrigin(sf::Vector2f(b.position.x + b.size.x / 2.f, b.position.y + b.size.y / 2.f));
    t.setPosition(sf::Vector2f(cx, y));
}

// ============================================================
// SIMPLE BUTTON
// ============================================================
class Button {
public:
    Button() = default;

    Button(const sf::Font& font, const std::string& label, sf::Vector2f pos, sf::Vector2f size)
        : text_(font)
    {
        rect_.setSize(size);
        rect_.setPosition(pos);
        rect_.setFillColor(sf::Color(35, 40, 55));
        rect_.setOutlineThickness(0.f); // simple, no border
        rect_.setOutlineColor(sf::Color(0, 0, 0, 0));

        text_.setString(label);
        text_.setCharacterSize(18);
        text_.setFillColor(sf::Color(235, 238, 245));

        auto b = text_.getLocalBounds();
        text_.setOrigin(sf::Vector2f(b.position.x + b.size.x / 2.f, b.position.y + b.size.y / 2.f));
        text_.setPosition(pos + size * 0.5f);
    }

    void setActive(bool a) { active_ = a; }

    void update(const sf::Vector2f& mousePos) {
        hovered_ = hit(rect_.getGlobalBounds(), mousePos);

        if (active_) {
            rect_.setFillColor(sf::Color(45, 60, 90));
        } else if (hovered_) {
            rect_.setFillColor(sf::Color(45, 50, 70));
        } else {
            rect_.setFillColor(sf::Color(35, 40, 55));
        }
    }

    bool clicked(const sf::Vector2f& mousePos) const {
        return hit(rect_.getGlobalBounds(), mousePos);
    }

    void draw(sf::RenderWindow& w) const {
        w.draw(rect_);
        w.draw(text_);
    }

private:
    bool hovered_{false};
    bool active_{false};
    sf::RectangleShape rect_;
    sf::Text text_;
};

// ============================================================
// GRAPH DRAWING (UI) - uses Backend::g_nodes, Backend::g_adj
// ============================================================
static sf::Vector2f graphPosNormalizedByName(const std::string& name) {
   
    if (name == "Mingora")         return {0.06f, 0.43f};
    if (name == "SwatRiverPoint")  return {0.12f, 0.31f};
    if (name == "KhwazaKhela")     return {0.16f, 0.44f};
    if (name == "Bahrain")         return {0.26f, 0.36f};
    if (name == "Kalam")           return {0.36f, 0.26f};

    if (name == "Mansehra")        return {0.16f, 0.70f};
    if (name == "Besham")          return {0.28f, 0.76f};
    if (name == "Dasu")            return {0.40f, 0.80f};
    if (name == "LotarSegment")    return {0.50f, 0.76f};
    if (name == "Chilas")          return {0.62f, 0.68f};
    if (name == "Jaglot")          return {0.70f, 0.58f};

    if (name == "Gilgit")          return {0.76f, 0.46f};
    if (name == "Danyor")          return {0.80f, 0.38f};
    if (name == "Hunza")           return {0.83f, 0.28f};
    if (name == "Gulmit")          return {0.85f, 0.20f};
    if (name == "Sost")            return {0.88f, 0.12f};

    return {0.1f, 0.2f};
}

static sf::Vector2f toPanel(sf::Vector2f panelPos, sf::Vector2f panelSize, sf::Vector2f norm) {
    // add margins
    float mx = 18.f, my = 56.f;
    float w = panelSize.x - 2.f * mx;
    float h = panelSize.y - (my + 18.f);
    return {panelPos.x + mx + norm.x * w, panelPos.y + my + norm.y * h};
}

static void drawGraphView(sf::RenderWindow& window, const sf::Font& font,
                          sf::Vector2f panelPos, sf::Vector2f panelSize) {
    
    sf::Text hint = makeText(font, "Edge weights are travel minutes. Roads blocked in Road Control disappear here.", 13, sf::Color(165, 175, 195));
    hint.setPosition({panelPos.x + 18.f, panelPos.y + 50.f});
    window.draw(hint);

    const auto& nodes = Backend::g_nodes;
    const auto& adj   = Backend::g_adj;

    // Draw edges (avoid duplicates)
sf::VertexArray line(sf::PrimitiveType::Lines, 2);
    sf::Text wText(font);
    wText.setCharacterSize(8);
    wText.setFillColor(sf::Color(180, 190, 210));

    for (int u = 0; u < (int)nodes.size(); u++) {
        sf::Vector2f pu = toPanel(panelPos, panelSize, graphPosNormalizedByName(nodes[u]));
        for (auto [v, w] : adj[u]) {
            if (v < u) continue;
            sf::Vector2f pv = toPanel(panelPos, panelSize, graphPosNormalizedByName(nodes[v]));

            line[0].position = pu;
            line[1].position = pv;
            line[0].color = sf::Color(90, 110, 160);
            line[1].color = sf::Color(90, 110, 160);
            window.draw(line);

            sf::Vector2f mid((pu.x + pv.x) / 2.f, (pu.y + pv.y) / 2.f);
            wText.setString(std::to_string(w) + "m");
            
            // Center the text on the midpoint (SFML 3 style: use position and size)
            auto bounds = wText.getLocalBounds();
            sf::Vector2f origin(bounds.position.x + bounds.size.x / 2.f, bounds.position.y + bounds.size.y / 2.f);
            wText.setOrigin(origin);
            wText.setPosition(mid);
            
            window.draw(wText);
        }
    }
    // Draw nodes
    sf::CircleShape dot(2.f);
    dot.setOrigin({2.f, 2.f});
    dot.setFillColor(sf::Color(235, 238, 245));
    dot.setOutlineThickness(1.f);
    dot.setOutlineColor(sf::Color(40, 55, 95));

    sf::Text label(font);
    label.setCharacterSize(10);
    label.setFillColor(sf::Color(210, 215, 225));

    for (int i = 0; i < (int)nodes.size(); i++) {
        sf::Vector2f p = toPanel(panelPos, panelSize, graphPosNormalizedByName(nodes[i]));
        dot.setPosition(p);
        window.draw(dot);
       
        label.setString(nodes[i]);
        label.setPosition(sf::Vector2f(p.x + 8.f, p.y - 10.f));

        window.draw(label);
    }
}

// ============================================================
// SCREENS / TABS
// ============================================================
enum class Screen { Title, MainMenu, About, Dashboard };
enum class DashTab { Alerts, Graph, Resources, DispatchPlan, RoadControl };

int main() {
    // Window
    const sf::Vector2u WIN(1100, 650);
    sf::RenderWindow window(sf::VideoMode(WIN), "DROS");
    window.setFramerateLimit(60);

    // Font
    sf::Font font;
    if (!font.openFromFile("Fredoka_SemiExpanded-Regular.ttf")) {
        std::cout << "Font not found. Put Fredoka_SemiExpanded-Regular.ttf next to your .exe\n";
        return 1;
    }

    // Theme
    const sf::Color BG(18, 20, 28);
    const sf::Color CARD(24, 28, 38);
    const sf::Color CARD_OUTLINE(80, 90, 110);
    const sf::Color MUTED(165, 175, 195);

    // Card layout
    sf::Vector2f cardPos(120.f, 80.f);
    sf::Vector2f cardSize(860.f, 480.f);
    float cx = cardPos.x + cardSize.x / 2.f;

    sf::RectangleShape card(cardSize);
    card.setPosition(cardPos);
    card.setFillColor(CARD);
    card.setOutlineThickness(1.f);
    card.setOutlineColor(CARD_OUTLINE);

    // Title screen texts
    sf::Text t1 = makeText(font, "DROS", 56, sf::Color::White);
    sf::Text t2 = makeText(font, "Disaster Response Optimization System", 18, MUTED);
    sf::Text t3 = makeText(font, "Press ENTER to continue", 18, sf::Color(210, 215, 225));
    sf::Clock blink;

    centerX(t1, cx, cardPos.y + 150.f);
    centerX(t2, cx, cardPos.y + 215.f);
    centerX(t3, cx, cardPos.y + 330.f);

    // Main menu buttons
    const float BTN_W = 320.f;
    const float BTN_H = 52.f;
    const float GAP   = 16.f;

    sf::Text mmTitle = makeText(font, "Main Menu", 26, sf::Color::White);
    sf::Text mmSub   = makeText(font, "Start the system to view alerts, graph, resources and road controls.", 15, MUTED);
    centerX(mmTitle, cx, cardPos.y + 120.f);
    centerX(mmSub,   cx, cardPos.y + 155.f);

    float menuBtnX = cx - BTN_W / 2.f;
    float menuBtnY = cardPos.y + 220.f;

    Button btnStart(font, "Start System", {menuBtnX, menuBtnY},                 {BTN_W, BTN_H});
    Button btnAbout(font, "About",        {menuBtnX, menuBtnY + (BTN_H+GAP)},   {BTN_W, BTN_H});
    Button btnExit(font,  "Exit",         {menuBtnX, menuBtnY + 2*(BTN_H+GAP)}, {BTN_W, BTN_H});

    // About screen
    sf::Text abTitle = makeText(font, "About DROS", 26, sf::Color::White);
    centerX(abTitle, cx, cardPos.y + 120.f);

    sf::Text abBody = makeText(
        font,
        "DROS uses classic DSA to optimize disaster response:\n\n"
        "1) Priority Queue (Heap): auto incoming disaster alerts\n"
        "2) Graph + Dijkstra: shortest travel-time routes\n"
        "3) Greedy Allocation: pick closest available resource\n"
        "4) Dynamic Road Control: block/unblock roads, routes update\n\n"
        "Inspired by northern Pakistan incident response challenges.\n\n"
        "Press B to go back.",
        16, MUTED
    );
    abBody.setPosition({cardPos.x + 40.f, cardPos.y + 170.f});

    // Dashboard layout
    sf::RectangleShape dashCard(cardSize);
    dashCard.setPosition(cardPos);
    dashCard.setFillColor(CARD);
    dashCard.setOutlineThickness(1.f);
    dashCard.setOutlineColor(CARD_OUTLINE);

    float sidebarW = 220.f;

    sf::RectangleShape sidebar({sidebarW, cardSize.y});
    sidebar.setPosition(cardPos);
    sidebar.setFillColor(sf::Color(20, 22, 30));
    sidebar.setOutlineThickness(1.f);
    sidebar.setOutlineColor(CARD_OUTLINE);

    sf::RectangleShape mainPanel({cardSize.x - sidebarW, cardSize.y});
    mainPanel.setPosition({cardPos.x + sidebarW, cardPos.y});
    mainPanel.setFillColor(CARD);

    sf::Text dashTitle = makeText(font, "DROS Dashboard", 20, sf::Color::White);
    dashTitle.setPosition({cardPos.x + 16.f, cardPos.y + 16.f});

    // Sidebar buttons
    float sbX = cardPos.x + 12.f;
    float sbY = cardPos.y + 60.f;
    float sbW = sidebarW - 24.f;
    float sbH = 40.f;
    float sbGap = 10.f;

    Button tabAlerts(font,      "1) Alerts",        {sbX, sbY + 0*(sbH+sbGap)}, {sbW, sbH});
    Button tabGraph(font,       "2) Graph View",    {sbX, sbY + 1*(sbH+sbGap)}, {sbW, sbH});
    Button tabResources(font,   "3) Resources",     {sbX, sbY + 2*(sbH+sbGap)}, {sbW, sbH});
    Button tabDispatch(font,    "4) Dispatch Plan", {sbX, sbY + 3*(sbH+sbGap)}, {sbW, sbH});
    Button tabRoads(font,       "5) Road Control",  {sbX, sbY + 4*(sbH+sbGap)}, {sbW, sbH});
    Button tabLogout(font,      "Back to Menu",     {sbX, cardPos.y + cardSize.y - 56.f}, {sbW, sbH});

    // Content area
    sf::Text tabTitle = makeText(font, "Alerts", 22, sf::Color::White);
    tabTitle.setPosition({cardPos.x + sidebarW + 24.f, cardPos.y + 18.f});

    sf::Text tabBody = makeText(font, "", 15, MUTED);
    tabBody.setPosition({cardPos.x + sidebarW + 24.f, cardPos.y + 60.f});

    // State
    Screen screen = Screen::Title;
    DashTab activeTab = DashTab::Alerts;
    int roadPage = 0;

    auto setTab = [&](DashTab t) {
        activeTab = t;
        tabAlerts.setActive(false);
        tabGraph.setActive(false);
        tabResources.setActive(false);
        tabDispatch.setActive(false);
        tabRoads.setActive(false);

        if (t == DashTab::Alerts) {
            tabAlerts.setActive(true);
            tabTitle.setString("Alerts");
        } else if (t == DashTab::Graph) {
            tabGraph.setActive(true);
            tabTitle.setString("Graph View");
        } else if (t == DashTab::Resources) {
            tabResources.setActive(true);
            tabTitle.setString("Resources");
        } else if (t == DashTab::DispatchPlan) {
            tabDispatch.setActive(true);
            tabTitle.setString("Dispatch Plan");
        } else if (t == DashTab::RoadControl) {
            tabRoads.setActive(true);
            tabTitle.setString("Road Control");
        }
    };

    // Initialize backend once when program starts
    Backend::initializeSystem();

    // Footer
    sf::Text footer = makeText(font, "Esc: Exit", 13, sf::Color(120, 130, 150));
    footer.setPosition({16.f, (float)WIN.y - 26.f});

    // Main loop
    sf::Clock appClock;
    while (window.isOpen()) {
        int nowSec = (int)appClock.getElapsedTime().asSeconds();
        Backend::updateIncomingDisasters(nowSec);

        sf::Vector2f mousePos = window.mapPixelToCoords(sf::Mouse::getPosition(window));

        // Hover updates
        if (screen == Screen::MainMenu) {
            btnStart.update(mousePos);
            btnAbout.update(mousePos);
            btnExit.update(mousePos);
        } else if (screen == Screen::Dashboard) {
            tabAlerts.update(mousePos);
            tabGraph.update(mousePos);
            tabResources.update(mousePos);
            tabDispatch.update(mousePos);
            tabRoads.update(mousePos);
            tabLogout.update(mousePos);
        }

        // Refresh content text continuously (except Graph which is drawn visually)
        if (screen == Screen::Dashboard) {
            if (activeTab == DashTab::Alerts) {
                tabBody.setString(Backend::getTopKDisastersString(7));
            } else if (activeTab == DashTab::Resources) {
                tabBody.setString(Backend::getResourcesString());
            } else if (activeTab == DashTab::DispatchPlan) {
                tabBody.setString(Backend::getDispatchPlanString());
            } else if (activeTab == DashTab::RoadControl) {
                tabBody.setString(Backend::getRoadControlString(roadPage, 8));
            } else {
                // Graph tab: keep only a small note (graph is drawn)
                tabBody.setString("Graph is drawn on the right panel.\n\nTip: Use Road Control to block roads and observe changes.");
            }
        }

        while (auto eOpt = window.pollEvent()) {
            const sf::Event& e = *eOpt;

            if (e.is<sf::Event::Closed>()) window.close();

            if (e.is<sf::Event::KeyPressed>()) {
                const auto* kp = e.getIf<sf::Event::KeyPressed>();
                if (kp && kp->code == sf::Keyboard::Key::Escape) window.close();

                // Title screen
                if (screen == Screen::Title && kp && kp->code == sf::Keyboard::Key::Enter) {
                    screen = Screen::MainMenu;
                }

                // About screen
                if (screen == Screen::About && kp && kp->code == sf::Keyboard::Key::B) {
                    screen = Screen::MainMenu;
                }

                // Dashboard hotkeys
                if (screen == Screen::Dashboard && kp) {
                    // quick tab switching
                    if (kp->code == sf::Keyboard::Key::Num1) setTab(DashTab::Alerts);
                    if (kp->code == sf::Keyboard::Key::Num2) setTab(DashTab::Graph);
                    if (kp->code == sf::Keyboard::Key::Num3) setTab(DashTab::Resources);
                    if (kp->code == sf::Keyboard::Key::Num4) setTab(DashTab::DispatchPlan);
                    if (kp->code == sf::Keyboard::Key::Num5) setTab(DashTab::RoadControl);

                    // Actions by tab
                    if (activeTab == DashTab::Alerts) {
                        if (kp->code == sf::Keyboard::Key::X) {
                            string msg;
                            Backend::popTopDisaster(msg);
                        }
                        if (kp->code == sf::Keyboard::Key::D) {
                            Backend::dispatchToTopDisaster();
                        }
                    } else if (activeTab == DashTab::Resources) {
                        if (kp->code == sf::Keyboard::Key::D) {
                            Backend::dispatchToTopDisaster();
                        }
                        if (kp->code == sf::Keyboard::Key::R) {
                            Backend::resetResources();
                        }
                    } else if (activeTab == DashTab::DispatchPlan) {
                        if (kp->code == sf::Keyboard::Key::D) {
                            Backend::dispatchToTopDisaster();
                        }
                    } else if (activeTab == DashTab::RoadControl) {
                        // page controls
                        if (kp->code == sf::Keyboard::Key::N) roadPage++;
                        if (kp->code == sf::Keyboard::Key::P) roadPage = max(0, roadPage - 1);

                        // toggle visible road by keys 1..8 (per page)
                        auto tryToggle = [&](int localOneBased) {
                            int idx = roadPage * 8 + (localOneBased - 1);
                            string msg;
                            Backend::toggleEdge(idx, msg);
                        };

                        if (kp->code == sf::Keyboard::Key::Num1) tryToggle(1);
                        if (kp->code == sf::Keyboard::Key::Num2) tryToggle(2);
                        if (kp->code == sf::Keyboard::Key::Num3) tryToggle(3);
                        if (kp->code == sf::Keyboard::Key::Num4) tryToggle(4);
                        if (kp->code == sf::Keyboard::Key::Num5) tryToggle(5);
                        if (kp->code == sf::Keyboard::Key::Num6) tryToggle(6);
                        if (kp->code == sf::Keyboard::Key::Num7) tryToggle(7);
                        if (kp->code == sf::Keyboard::Key::Num8) tryToggle(8);
                    }
                }
            }

            if (e.is<sf::Event::MouseButtonPressed>()) {
                const auto* mb = e.getIf<sf::Event::MouseButtonPressed>();
                if (!mb) continue;
                if (mb->button != sf::Mouse::Button::Left) continue;

                // Main menu clicks
                if (screen == Screen::MainMenu) {
                    if (btnStart.clicked(mousePos)) {
                        screen = Screen::Dashboard;
                        setTab(DashTab::Alerts);
                    } else if (btnAbout.clicked(mousePos)) {
                        screen = Screen::About;
                    } else if (btnExit.clicked(mousePos)) {
                        window.close();
                    }
                }
                // Dashboard clicks
                else if (screen == Screen::Dashboard) {
                    if (tabAlerts.clicked(mousePos)) setTab(DashTab::Alerts);
                    else if (tabGraph.clicked(mousePos)) setTab(DashTab::Graph);
                    else if (tabResources.clicked(mousePos)) setTab(DashTab::Resources);
                    else if (tabDispatch.clicked(mousePos)) setTab(DashTab::DispatchPlan);
                    else if (tabRoads.clicked(mousePos)) setTab(DashTab::RoadControl);
                    else if (tabLogout.clicked(mousePos)) {
                        screen = Screen::MainMenu;
                    }
                }
            }
        }

        // Blink prompt on Title
        if (screen == Screen::Title) {
            float t = blink.getElapsedTime().asSeconds();
            bool visible = ((int)(t * 2.f) % 2) == 0;
            t3.setFillColor(visible ? sf::Color(210, 215, 225) : sf::Color(210, 215, 225, 70));
        }

        // Draw
        window.clear(BG);

        if (screen == Screen::Title) {
            window.draw(card);
            window.draw(t1);
            window.draw(t2);
            window.draw(t3);
        } else if (screen == Screen::MainMenu) {
            window.draw(card);
            window.draw(mmTitle);
            window.draw(mmSub);
            btnStart.draw(window);
            btnAbout.draw(window);
            btnExit.draw(window);
        } else if (screen == Screen::About) {
            window.draw(card);
            window.draw(abTitle);
            window.draw(abBody);
        } else if (screen == Screen::Dashboard) {
            window.draw(dashCard);
            window.draw(sidebar);
            window.draw(mainPanel);
            window.draw(dashTitle);

            tabAlerts.draw(window);
            tabGraph.draw(window);
            tabResources.draw(window);
            tabDispatch.draw(window);
            tabRoads.draw(window);
            tabLogout.draw(window);

            window.draw(tabTitle);

            // Content
            if (activeTab == DashTab::Graph) {
                // Graph visualization
                sf::Vector2f panelPos = {cardPos.x + sidebarW, cardPos.y};
                sf::Vector2f panelSize = {cardSize.x - sidebarW, cardSize.y};
                drawGraphView(window, font, panelPos, panelSize);
            } else {
                window.draw(tabBody);
            }
        }

        window.draw(footer);
        window.display();
    }

    return 0;
}
