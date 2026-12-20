#include "Coordination/OfflineForm.h"

#include "Coordination/TimeUtils.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <string>

namespace equilorien::coordination {

namespace {

std::string escapeHtml(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out.push_back(c);
        }
    }
    return out;
}

std::string stateOptions(AvailabilityState selected)
{
    static constexpr std::array<AvailabilityState, 7> kStates{
        AvailabilityState::Available, AvailabilityState::Preferred, AvailabilityState::Inconvenient,
        AvailabilityState::Negotiable, AvailabilityState::Unavailable, AvailabilityState::Unknown,
        AvailabilityState::Unconfirmed};
    std::string out;
    for (const auto state : kStates) {
        out += "<option value=\"";
        out += toString(state);
        out += '"';
        if (state == selected) {
            out += " selected";
        }
        out += '>';
        out += toString(state);
        out += " - ";
        out += stateMeaning(state);
        out += "</option>";
    }
    return out;
}

std::string privacyOptions(PrivacyRestriction selected)
{
    static constexpr std::array<PrivacyRestriction, 4> kValues{
        PrivacyRestriction::Private, PrivacyRestriction::OrganizerOnly,
        PrivacyRestriction::SharedWithGroup, PrivacyRestriction::Public};
    std::string out;
    for (const auto value : kValues) {
        out += "<option value=\"";
        out += toString(value);
        out += '"';
        if (value == selected) {
            out += " selected";
        }
        out += '>';
        out += toString(value);
        out += "</option>";
    }
    return out;
}

} // namespace

std::string generateOfflineAvailabilityForm(const OfflineFormOptions& options)
{
    // A form carrying the participant's identity is itself a sharing artifact.
    // When the data is not shareable (or private) the identity is omitted and
    // the form is marked as local-only.
    const bool externallyShareable =
        options.shareable && options.privacy != PrivacyRestriction::Private;
    const std::string participantIdValue = externallyShareable ? options.participantId : std::string{};
    const std::string displayNameValue = externallyShareable ? options.participantDisplayName : std::string{};
    const std::string ownerLabel = displayNameValue.empty() ? std::string("you") : displayNameValue;

    const int maxDays = std::max(1, options.maxDays);
    LocalDate rangeBegin = options.rangeBegin;
    LocalDate rangeEnd = options.rangeEnd;
    if (rangeEnd < rangeBegin) {
        rangeEnd = rangeBegin.addDays(6);
    }
    const LocalDate cappedEnd = rangeBegin.addDays(static_cast<std::int64_t>(maxDays) - 1);
    if (cappedEnd < rangeEnd) {
        rangeEnd = cappedEnd;
    }

    std::ostringstream rows;
    for (LocalDate date = rangeBegin; date <= rangeEnd; date = date.addDays(1)) {
        rows << "<tr>"
             << "<td><input class=\"date\" type=\"date\" value=\"" << date.toIsoString() << "\"></td>"
             << "<td><select class=\"state\">" << stateOptions(AvailabilityState::Unknown) << "</select></td>"
             << "<td><input class=\"begin\" type=\"time\" value=\"09:00\"></td>"
             << "<td><input class=\"end\" type=\"time\" value=\"18:00\"></td>"
             << "<td><input class=\"note\" type=\"text\" placeholder=\"optional note\"></td>"
             << "</tr>";
    }

    std::ostringstream instructions;
    if (options.instructions.empty()) {
        instructions << "<li>Mark each day honestly: <em>unknown</em> and <em>unconfirmed</em> are never treated as free.</li>"
                     << "<li><em>negotiable</em> means a commitment could move, but only if you approve it later.</li>"
                     << "<li>Add a row for every extra window. Export the response file and send it back.</li>";
    } else {
        for (const auto& line : options.instructions) {
            instructions << "<li>" << escapeHtml(line) << "</li>";
        }
    }

    std::ostringstream html;
    html << "<!DOCTYPE html>\n"
         << "<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
         << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
         << "<title>" << escapeHtml(options.title) << "</title>\n"
         << "<style>\n"
         << "body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;margin:0;background:#f6f6f4;color:#1d1d1b}\n"
         << "main{max-width:960px;margin:0 auto;padding:24px}\n"
         << "h1{font-size:1.5rem;margin:0 0 8px}\n"
         << "section{background:#fff;border:1px solid #ddd;border-radius:8px;padding:16px;margin:16px 0}\n"
         << "table{width:100%;border-collapse:collapse}\n"
         << "th,td{text-align:left;padding:6px;border-bottom:1px solid #eee;vertical-align:middle}\n"
         << "input,select{font:inherit;padding:4px}\n"
         << "input[type=text]{width:100%}\n"
         << "button{font:inherit;padding:8px 14px;border-radius:6px;border:1px solid #333;background:#fff;cursor:pointer}\n"
         << "button.primary{background:#1d1d1b;color:#fff}\n"
         << "pre{white-space:pre-wrap;word-break:break-word;background:#111;color:#eee;padding:12px;border-radius:8px}\n"
         << ".row{display:flex;gap:16px;flex-wrap:wrap;margin:8px 0}\n"
         << ".row label{display:flex;flex-direction:column;gap:4px}\n"
         << "</style>\n</head>\n<body>\n<main>\n"
         << "<h1>" << escapeHtml(options.title) << "</h1>\n"
         << "<p>This form belongs to " << escapeHtml(ownerLabel)
         << ". It runs entirely on this computer: no account, no network request, no data leaves the machine.</p>\n"
         << (!externallyShareable ? std::string("<p class=\"notice\">This form is local-only: the availability is private or marked not shareable, so no participant identity is embedded and the form must not be forwarded.</p>\n") : std::string{}) << "<section><h2>How to fill it in</h2><ul>" << instructions.str() << "</ul></section>\n"
         << "<form id=\"availability-form\" onsubmit=\"return false\">\n"
         << "<section><div class=\"row\">\n"
         << "<label>Display name<input id=\"display-name\" type=\"text\" value=\""
         << escapeHtml(displayNameValue) << "\"></label>\n"
         << "<label>Participant id<input id=\"participant-id\" type=\"text\" value=\""
         << escapeHtml(participantIdValue) << "\"></label>\n"
         << "<label>Time zone<input id=\"time-zone\" type=\"text\" value=\"" << escapeHtml(options.timeZoneId)
         << "\"></label>\n"
         << "<label>Request id<input id=\"request-id\" type=\"text\" value=\"" << escapeHtml(options.requestId)
         << "\" readonly></label>\n"
         << "</div><div class=\"row\">\n"
         << "<label>First day<input id=\"range-begin\" type=\"date\" value=\"" << rangeBegin.toIsoString()
         << "\"></label>\n"
         << "<label>Last day<input id=\"range-end\" type=\"date\" value=\"" << rangeEnd.toIsoString()
         << "\"></label>\n"
         << "<label>Privacy<select id=\"privacy\">" << privacyOptions(options.privacy) << "</select></label>\n"
         << "<label>Shareable<select id=\"shareable\"><option value=\"true\""
         << (options.shareable ? " selected" : "") << ">yes</option><option value=\"false\""
         << (options.shareable ? "" : " selected") << ">no</option></select></label>\n"
         << "</div></section>\n"
         << "<section><h2>Availability</h2>\n"
         << "<table id=\"entries\"><thead><tr><th>Day</th><th>State</th><th>From</th><th>To</th><th>Note</th></tr></thead>\n"
         << "<tbody>\n" << rows.str() << "</tbody></table>\n"
         << "<p><button type=\"button\" id=\"add-row\">Add another window</button></p>\n"
         << "</section>\n"
         << "<section><button type=\"button\" class=\"primary\" id=\"export\">Export response file</button>\n"
         << "<p>Nothing is uploaded. The button downloads a JSON file you can send back.</p></section>\n"
         << "</form>\n<pre id=\"preview\" hidden></pre>\n</main>\n"
         << "<script>\n(function(){\n"
         << "var FORMAT_ID='equilorien-availability';\n"
         << "var SCHEMA_VERSION=1;\n"
         << "function pad(value){return value<10?'0'+value:String(value);}\n"
         << "function zonedToUtc(dateText,timeText,zone){\n"
         << "  var dateParts=dateText.split('-').map(Number);\n"
         << "  var timeParts=timeText.split(':').map(Number);\n"
         << "  var guess=Date.UTC(dateParts[0],dateParts[1]-1,dateParts[2],timeParts[0],timeParts[1],0);\n"
         << "  try{\n"
         << "    var formatter=new Intl.DateTimeFormat('en-US',{timeZone:zone,hour12:false,year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit'});\n"
         << "    var parts=formatter.formatToParts(new Date(guess));\n"
         << "    var map={};\n"
         << "    parts.forEach(function(part){map[part.type]=part.value;});\n"
         << "    var asUtc=Date.UTC(Number(map.year),Number(map.month)-1,Number(map.day),Number(map.hour)%24,Number(map.minute),Number(map.second));\n"
         << "    return Math.floor((guess-(asUtc-guess))/1000);\n"
         << "  }catch(error){ return Math.floor(guess/1000); }\n"
         << "}\n"
         << "function newRow(){\n"
         << "  var row=document.createElement('tr');\n"
         << "  row.innerHTML='<td><input class=\"date\" type=\"date\"></td>'\n"
         << "    +'<td><select class=\"state\">' + document.querySelector('#entries .state').innerHTML + '</select></td>'\n"
         << "    +'<td><input class=\"begin\" type=\"time\" value=\"09:00\"></td>'\n"
         << "    +'<td><input class=\"end\" type=\"time\" value=\"18:00\"></td>'\n"
         << "    +'<td><input class=\"note\" type=\"text\" placeholder=\"optional note\"></td>';\n"
         << "  document.querySelector('#entries tbody').appendChild(row);\n"
         << "}\n"
         << "function collect(){\n"
         << "  var zone=document.getElementById('time-zone').value.trim()||'UTC';\n"
         << "  var entries=[];\n"
         << "  Array.prototype.forEach.call(document.querySelectorAll('#entries tbody tr'),function(row){\n"
         << "    var date=row.querySelector('.date').value;\n"
         << "    var begin=row.querySelector('.begin').value;\n"
         << "    var end=row.querySelector('.end').value;\n"
         << "    if(!date||!begin||!end){return;}\n"
         << "    var beginSeconds=zonedToUtc(date,begin,zone);\n"
         << "    var endSeconds=zonedToUtc(date,end,zone);\n"
         << "    if(endSeconds<=beginSeconds){endSeconds=beginSeconds+86400;}\n"
         << "    entries.push({begin:beginSeconds,end:endSeconds,state:row.querySelector('.state').value,note:row.querySelector('.note').value,fromRecurrence:false});\n"
         << "  });\n"
         << "  var packageId=typeof crypto!=='undefined'&&crypto.randomUUID?crypto.randomUUID():'offline-'+Date.now();\n"
         << "  return {format:FORMAT_ID,schemaVersion:SCHEMA_VERSION,kind:'response',packageId:packageId,requestId:document.getElementById('request-id').value,timeZone:zone,participant:{id:document.getElementById('participant-id').value,displayName:document.getElementById('display-name').value},range:{begin:document.getElementById('range-begin').value,end:document.getElementById('range-end').value},generatedAt:Math.floor(Date.now()/1000),source:'offline-form',privacy:document.getElementById('privacy').value,shareable:document.getElementById('shareable').value==='true',confirmed:true,entries:entries};\n"
         << "}\n"
         << "document.getElementById('add-row').addEventListener('click',newRow);\n"
         << "document.getElementById('export').addEventListener('click',function(){\n"
         << "  var data=collect();\n"
         << "  var text=JSON.stringify(data,null,2);\n"
         << "  var preview=document.getElementById('preview');\n"
         << "  preview.hidden=false; preview.textContent=text;\n"
         << "  var blob=new Blob([text],{type:'application/json'});\n"
         << "  var url=URL.createObjectURL(blob);\n"
         << "  var link=document.createElement('a');\n"
         << "  link.href=url; link.download='availability-response.json';\n"
         << "  document.body.appendChild(link); link.click(); link.remove();\n"
         << "  URL.revokeObjectURL(url);\n"
         << "});\n"
         << "})();\n</script>\n</body>\n</html>\n";

    return html.str();
}

} // namespace equilorien::coordination
