#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game {

// What somebody told the player, for the notebook: it doesn't say whether it is true.
struct Claim
{
    std::string text, who;
    double      clock = 0;              // the trains' clock when it was said
};

// What a game remembers of its story: the marks its conversations have left, and the claims.
struct Story
{
    std::string           first_name;   // Byrne's, as typed; nobody ever says it (docs/story/01-the-flight-down.md)
    std::set<std::string> marks;
    std::vector<Claim>    claims;

    // Whether a mark was left: `caught` holds for any `caught_...` too.
    bool has(std::string_view mark) const;
    // "a, not b": all of them. Nothing holds always.
    bool holds(std::string_view when) const;
};

// A conversation as written (assets/story/*.talk; the format: docs/story/01-the-flight-down.md).
struct TalkScene
{
    struct Speaker { std::string tag, name, stranger; };
    struct Step
    {
        enum class Kind : unsigned char { Line, Claim, Mark } kind = Kind::Line;
        std::string text;               // a mark's name
        std::string name, when;         // a line's, `name` being its recording's too
        int         speaker = 0;        // whose; a claim's is the last to have spoken
    };
    struct Answer
    {
        std::string              text, when, to;
        std::vector<std::string> marks;
    };
    struct Node
    {
        std::string           name;
        std::optional<double> at;       // s of the scene's own timetable it doesn't start before
        bool                  always = false;   // starts then, whatever is still unsaid
        std::vector<Step>     steps;
        std::vector<Answer>   answers;
        std::string           to;       // with no answers; empty: the end
        bool                  end = false;
    };
    std::string          name;
    std::vector<Speaker> speakers;
    std::vector<Node>    nodes;         // the first is where it starts

    int find(std::string_view node) const;
    // None if it doesn't read or doesn't hang together, and why.
    static std::optional<TalkScene> parse(std::string_view text, std::string& error);
    static std::optional<TalkScene> load(const std::string& path);      // says why not on stderr
};

// A conversation under way: what is on show, and what the player may answer. It draws nothing and has no clock.
class Talk
{
public:
    void start(TalkScene scene, Story& story);
    void stop() { m_node = -1; }
    bool active() const { return m_node >= 0; }

    // `dt` is how long the lines have been up; `at` the time in the scene's timetable, which may stand still or run
    // ahead of it; `clock` what the claims are noted at.
    void update(double dt, double at, double clock);

    // The line on show (none: a silence), who says it, and the answers to pick from, once the last line is up.
    const std::string&                    line() const { return m_line; }
    const std::string&                    line_name() const { return m_line_name; }     // its recording's
    std::string                           speaker() const;
    std::vector<const TalkScene::Answer*> answers() const;
    void                                  pick(size_t answer);
    void                                  go_on();      // enough of this line; does nothing where an answer is wanted
    const std::string&                    node() const;

    static double reading_time(std::string_view line);  // s a line stays up by itself

private:
    void begin(int node);
    void step(double clock);

    TalkScene         m_scene;
    Story*            m_story   = nullptr;
    int               m_node    = -1;
    size_t            m_step    = 0;
    bool              m_waiting = false;    // for the node's time
    bool              m_said    = false;    // every step of the node is done
    int               m_speaker = 0;
    double            m_shown = 0, m_left = 0;
    std::string       m_line, m_line_name;
    std::vector<bool> m_visited;
};

} // namespace game
