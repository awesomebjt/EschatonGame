#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game {

// Something in the notebook: what somebody told the player, what they saw for themselves, or what they made of two of
// those (game/notebook.h). It doesn't say whether it is true.
struct Claim
{
    enum class Kind : unsigned char { Said, Seen, Thought } kind = Kind::Said;
    std::string id;                     // for setting it against another; may be empty
    std::string text;
    std::string who, stranger, tag;     // Said: whose, and what they are called until the mark `met_<tag>`
    double      clock = 0;              // the trains' clock then
};

// What a game remembers of its story: the marks its conversations have left, and the claims.
struct Story
{
    std::string           first_name;   // Byrne's, as typed; nobody ever says it (docs/story/01-the-flight-down.md)
    std::set<std::string> marks;
    std::vector<Claim>    claims;
    // The story counts days of its own (docs/STORY.md): the station's, on whose 260th the player arrives.
    int                   day = 260;
    // What a scene's {flat} and the like stand for: places, which are found in the world as it loads.
    std::map<std::string, std::string> words;

    // "Day 260".
    std::string date() const { return "Day " + std::to_string(day); }
    // `text` with its {words} filled in.
    std::string fill(std::string_view text) const;
    // Whether a mark was left: `caught` holds for any `caught_...` too.
    bool has(std::string_view mark) const;
    // "a, not b": all of them. Nothing holds always.
    bool holds(std::string_view when) const;
    // Writes it down, unless it is there already.
    void note(Claim c);
    // Whose words a claim is, as the player knows them by now.
    const std::string& teller(const Claim& c) const;
};

// A conversation as written (assets/story/*.talk; the format: docs/story/01-the-flight-down.md).
struct TalkScene
{
    struct Speaker { std::string tag, name, stranger; };
    struct Step
    {
        enum class Kind : unsigned char { Line, Claim, Found, Mark } kind = Kind::Line;
        std::string text;               // a mark's name
        std::string name, when;         // a line's, `name` being its recording's too; of a claim or a find, its id
        int         speaker = 0;        // whose; a claim's is the last to have spoken, unless it says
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
    std::vector<Node>    nodes;         // the first is where it starts, unless it is started elsewhere
    bool                 waits = false; // nobody is talking: a line stays up until the player has read it

    int find(std::string_view node) const;
    // None if it doesn't read or doesn't hang together, and why.
    static std::optional<TalkScene> parse(std::string_view text, std::string& error);
    static std::optional<TalkScene> load(const std::string& path);      // says why not on stderr
};

// A conversation under way: what is on show, and what the player may answer. It draws nothing and has no clock.
class Talk
{
public:
    void start(TalkScene scene, Story& story, std::string_view node = {});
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
    // Whether the line on show stays until go_on: nobody is talking, and no answers follow it.
    bool                                  waits() const;
    const std::string&                    node() const;

    static double reading_time(std::string_view line);  // s a line stays up by itself

private:
    void begin(int node, bool keep_line = false);
    bool says_nothing(int node) const;      // a node that only asks for an answer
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
