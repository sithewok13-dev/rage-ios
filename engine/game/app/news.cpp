#include "engine/game/app/news.h"

namespace rage::app {

const std::vector<News>& news() {
    static const std::vector<News> kNews = {
        {0,
         "27 December 2026",
         {
             "If you copy or choose the wrong files, the app says what they are and what to do.",
             "This page is new.",
         }},
        {841,
         "27 December 2026",
         {
             "Stuck? The menu brings you back to the start of the place you are in, or to the place before.",
             "Vehicles show the armor, spikes and tires you put on them.",
             "The arrow leads to doors more exactly.",
             "Open country needs less work to draw.",
             "Simpler words everywhere in the app.",
         }},
    };
    return kNews;
}

std::string newsKey() { return news().empty() || news()[0].lines.empty() ? "" : news()[0].date + ": " + news()[0].lines[0]; }

}  // namespace rage::app
