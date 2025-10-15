#include <bits/stdc++.h>
using namespace std;

enum class Status { Accepted, Wrong_Answer, Runtime_Error, Time_Limit_Exceed };

static inline bool parseStatus(const string &s, Status &st){
    if(s=="Accepted"){ st=Status::Accepted; return true; }
    if(s=="Wrong_Answer"){ st=Status::Wrong_Answer; return true; }
    if(s=="Runtime_Error"){ st=Status::Runtime_Error; return true; }
    if(s=="Time_Limit_Exceed"){ st=Status::Time_Limit_Exceed; return true; }
    return false;
}

struct SubmissionRec{
    int problemIndex; // 0..M-1 or -1 for ALL queries not used here
    Status status;
    int time; // >=1
};

struct ProblemState{
    bool accepted = false;
    int acceptTime = 0;
    int wrongBeforeAcceptTotal = 0; // number of wrong submissions before first accept (final)
    int wrongSoFar = 0; // if not accepted yet, total wrong so far

    // Freeze snapshot fields (valid only when global frozen == true and until next freeze)
    bool snapshotUnsolvedAtFreeze = false; // true if unsolved at freeze time
    int snapshotWrongBeforeFreeze = 0; // x in -x/y or 0/y for frozen display
    int postFreezeSubmissionCount = 0; // y
    int postFreezeWrongUntilAccept = 0; // wrong after freeze until accept; only counts while not accepted
    bool unfreezedInThisScroll = false; // set true when this problem has been unfreezed during current scroll
};

struct Team{
    string name;
    vector<ProblemState> probs;

    // Truth metrics (considering all submissions regardless of current freeze)
    int solvedTrue = 0;
    long long penaltyTrue = 0;
    vector<int> solveTimesTrue; // solve times of all solved problems

    // Snapshot metrics for frozen scoreboard at time of FREEZE
    int solvedSnap = 0;
    long long penaltySnap = 0;
    vector<int> solveTimesSnap; // only solved before freeze

    // For detecting frozen problems existence
    int frozenProblemsWithY = 0; // number of problems with snapshotUnsolvedAtFreeze && postFreezeSubmissionCount>0 and not yet unfreezed

    // Submissions for query (append-only)
    vector<SubmissionRec> submissions;
};

struct JudgeSystem{
    bool started = false;
    bool frozen = false;
    int durationTime = 0;
    int problemCount = 0; // M

    vector<Team> teams;
    unordered_map<string,int> teamIndexByName;

    // Ranking after last FLUSH (order of indices into teams)
    vector<int> lastFlushedOrder; // if empty, use lexicographic by name

    // Helper: ensure team has probs sized to M
    void ensureTeamSize(Team &t){
        if((int)t.probs.size() < problemCount){
            t.probs.resize(problemCount);
        }
    }

    bool addTeam(const string &name){
        if(started){
            cout << "[Error]Add failed: competition has started.\n";
            return false;
        }
        if(teamIndexByName.count(name)){
            cout << "[Error]Add failed: duplicated team name.\n";
            return false;
        }
        Team t; t.name = name; t.probs.resize(problemCount);
        teamIndexByName[name] = (int)teams.size();
        teams.push_back(move(t));
        cout << "[Info]Add successfully.\n";
        return true;
    }

    void start(int dur, int m){
        if(started){
            cout << "[Error]Start failed: competition has started.\n";
            return;
        }
        started = true; durationTime = dur; problemCount = m;
        for(auto &t: teams) t.probs.assign(problemCount, ProblemState());
        // Initialize lastFlushedOrder to lexicographic order of team names
        lastFlushedOrder.resize(teams.size());
        iota(lastFlushedOrder.begin(), lastFlushedOrder.end(), 0);
        stable_sort(lastFlushedOrder.begin(), lastFlushedOrder.end(), [&](int a, int b){
            return teams[a].name < teams[b].name;
        });
        cout << "[Info]Competition starts.\n";
    }

    int problemIndexFromName(const string &p){
        // p is single uppercase letter
        if(p.size()!=1) return -1;
        char c = p[0];
        int idx = c - 'A';
        if(idx<0 || idx>=problemCount) return -1;
        return idx;
    }

    void recordSubmit(const string &pname, const string &tname, const string &statusStr, int time){
        int pidx = problemIndexFromName(pname);
        auto it = teamIndexByName.find(tname);
        if(it==teamIndexByName.end()) return; // Input guaranteed valid per spec
        int ti = it->second;
        Team &T = teams[ti];
        ensureTeamSize(T);
        Status st; parseStatus(statusStr, st);

        // Append to submission log
        T.submissions.push_back(SubmissionRec{pidx, st, time});

        ProblemState &PS = T.probs[pidx];
        if(PS.accepted){
            // Already solved earlier, nothing changes (only logs for query)
        }else{
            if(st==Status::Accepted){
                PS.accepted = true;
                PS.acceptTime = time;
                // Determine wrong before accept total
                int wrongBefore = PS.wrongSoFar; // includes all wrong so far (pre or post freeze)
                PS.wrongBeforeAcceptTotal = wrongBefore;
                // Update truth metrics immediately
                T.solvedTrue += 1;
                T.penaltyTrue += 20LL * wrongBefore + time;
                T.solveTimesTrue.push_back(time);
                // If currently frozen and this problem was unsolved at freeze, we must continue counting postFreezeSubmissionCount as submissions come, but ranking snapshot remains until unfreeze
                if(frozen && PS.snapshotUnsolvedAtFreeze){
                    // Stop counting postFreezeWrongUntilAccept for this problem; already finalized
                }
            }else{
                // Wrong submission
                PS.wrongSoFar += 1;
                if(frozen && PS.snapshotUnsolvedAtFreeze){
                    PS.postFreezeWrongUntilAccept += 1;
                }
            }
        }
        // Count y if frozen and the problem was unsolved at freeze
        if(frozen && T.probs[pidx].snapshotUnsolvedAtFreeze){
            PS.postFreezeSubmissionCount += 1;
            if(PS.postFreezeSubmissionCount==1) {
                T.frozenProblemsWithY += 1;
            }
        }
        // No output for SUBMIT
    }

    struct RankKey{
        int solved;
        long long penalty;
        // For tie-breaker: vector of solve times sorted descending, but comparing sequences lazily
        const vector<int>* solveTimesDescPtr;
        string name;
    };

    static bool lessRank(const RankKey &A, const RankKey &B){
        if(A.solved != B.solved) return A.solved > B.solved;
        if(A.penalty != B.penalty) return A.penalty < B.penalty;
        // compare solve times: smaller maximum wins -> that means compare descending lists: smaller value preferred
        const vector<int>& va = *A.solveTimesDescPtr;
        const vector<int>& vb = *B.solveTimesDescPtr;
        size_t n = min(va.size(), vb.size());
        for(size_t i=0;i<n;i++){
            if(va[i] != vb[i]) return va[i] < vb[i];
        }
        // lengths should be equal since solved equal; fall back to name
        return A.name < B.name;
    }

    bool lessRankSnapshotTeamIdx(int ia, int ib){
        const Team &A = teams[ia];
        const Team &B = teams[ib];
        if(A.solvedSnap != B.solvedSnap) return A.solvedSnap > B.solvedSnap;
        if(A.penaltySnap != B.penaltySnap) return A.penaltySnap < B.penaltySnap;
        const vector<int> &va = A.solveTimesSnap;
        const vector<int> &vb = B.solveTimesSnap;
        size_t n = min(va.size(), vb.size());
        for(size_t i=0;i<n;i++){
            if(va[i] != vb[i]) return va[i] < vb[i];
        }
        return A.name < B.name;
    }

    void buildFrozenSnapshot(){
        for(auto &t : teams){
            ensureTeamSize(t);
            t.solvedSnap = 0;
            t.penaltySnap = 0;
            t.solveTimesSnap.clear();
            t.frozenProblemsWithY = 0;
            for(int i=0;i<problemCount;i++){
                ProblemState &ps = t.probs[i];
                ps.snapshotUnsolvedAtFreeze = false;
                ps.snapshotWrongBeforeFreeze = 0;
                ps.postFreezeSubmissionCount = 0;
                ps.postFreezeWrongUntilAccept = 0;
                ps.unfreezedInThisScroll = false;
            }
            // Build snapshot from current truth BEFORE freezing
            for(int i=0;i<problemCount;i++){
                ProblemState &ps = t.probs[i];
                if(ps.accepted){
                    // Solved before freeze
                    t.solvedSnap += 1;
                    t.penaltySnap += 20LL * ps.wrongBeforeAcceptTotal + ps.acceptTime;
                    t.solveTimesSnap.push_back(ps.acceptTime);
                }else{
                    // Unsolved at freeze
                    ps.snapshotUnsolvedAtFreeze = true;
                    ps.snapshotWrongBeforeFreeze = ps.wrongSoFar;
                }
            }
            sort(t.solveTimesSnap.begin(), t.solveTimesSnap.end(), greater<int>());
        }
    }

    void cmdFlush(){
        cout << "[Info]Flush scoreboard.\n";
        // Recompute lastFlushedOrder using either truth (not frozen) or snapshot (frozen)
        vector<int> order(teams.size());
        iota(order.begin(), order.end(), 0);
        vector<RankKey> keys(teams.size());
        vector<vector<int>> tmpSolveTimesDesc(teams.size());
        for(size_t i=0;i<teams.size();++i){
            Team &t = teams[i];
            if(frozen){
                tmpSolveTimesDesc[i] = t.solveTimesSnap; // already sorted desc
                keys[i] = { t.solvedSnap, t.penaltySnap, &tmpSolveTimesDesc[i], t.name };
            }else{
                tmpSolveTimesDesc[i] = t.solveTimesTrue;
                sort(tmpSolveTimesDesc[i].begin(), tmpSolveTimesDesc[i].end(), greater<int>());
                keys[i] = { t.solvedTrue, t.penaltyTrue, &tmpSolveTimesDesc[i], t.name };
            }
        }
        stable_sort(order.begin(), order.end(), [&](int a, int b){
            return lessRank(keys[a], keys[b]);
        });
        lastFlushedOrder = move(order);
    }

    void cmdFreeze(){
        if(frozen){
            cout << "[Error]Freeze failed: scoreboard has been frozen.\n";
            return;
        }
        frozen = true;
        buildFrozenSnapshot();
        cout << "[Info]Freeze scoreboard.\n";
    }

    string problemCellDisplayFrozen(const Team &t, int i) const{
        const ProblemState &ps = t.probs[i];
        if(!ps.snapshotUnsolvedAtFreeze){
            // was solved before freeze
            // display +x with x wrong before accept
            int x = 0; // wrong before accept for pre-freeze solved
            // For pre-freeze solved, wrongBeforeAcceptTotal equals pre-freeze wrongs
            // ps.accepted must be true
            int wrong = 0;
            if(ps.accepted) wrong = ps.wrongBeforeAcceptTotal;
            if(wrong==0) return string("+");
            return string("+") + to_string(wrong);
        }else{
            // unsolved at freeze => show frozen style only if there are post-freeze submissions
            int x = ps.snapshotWrongBeforeFreeze;
            int y = ps.postFreezeSubmissionCount;
            if(y==0){
                // Not actually frozen (no post-freeze submissions): show normal non-frozen display
                if(x==0) return string(".");
                return string("-") + to_string(x);
            }
            if(x==0) return to_string(0) + "/" + to_string(y);
            return string("-") + to_string(x) + "/" + to_string(y);
        }
    }

    string problemCellDisplayUnfrozen(const Team &t, int i) const{
        const ProblemState &ps = t.probs[i];
        if(ps.accepted){
            int wrong = ps.wrongBeforeAcceptTotal;
            if(wrong==0) return string("+");
            return string("+") + to_string(wrong);
        }else{
            int wrong = ps.wrongSoFar;
            if(wrong==0) return string(".");
            return string("-") + to_string(wrong);
        }
    }

    struct RankBuildResult{
        vector<int> order;
        vector<RankKey> keys;
        vector<vector<int>> tmpSolveTimesDesc; // storage for pointers
    };

    RankBuildResult buildOrderUsingSnapshotOrTruth(bool useSnapshot){
        RankBuildResult R;
        R.order.resize(teams.size());
        iota(R.order.begin(), R.order.end(), 0);
        R.keys.resize(teams.size());
        R.tmpSolveTimesDesc.resize(teams.size());
        for(size_t i=0;i<teams.size();++i){
            Team &t = teams[i];
            if(useSnapshot){
                R.tmpSolveTimesDesc[i] = t.solveTimesSnap;
                R.keys[i] = { t.solvedSnap, t.penaltySnap, &R.tmpSolveTimesDesc[i], t.name };
            }else{
                R.tmpSolveTimesDesc[i] = t.solveTimesTrue;
                sort(R.tmpSolveTimesDesc[i].begin(), R.tmpSolveTimesDesc[i].end(), greater<int>());
                R.keys[i] = { t.solvedTrue, t.penaltyTrue, &R.tmpSolveTimesDesc[i], t.name };
            }
        }
        stable_sort(R.order.begin(), R.order.end(), [&](int a, int b){
            return lessRank(R.keys[a], R.keys[b]);
        });
        return R;
    }

    void printScoreboardLine(const Team &t, int ranking, bool useFrozenView){
        // team_name ranking solved_count total_penalty A B C ...
        int solved = useFrozenView ? t.solvedSnap : t.solvedTrue;
        long long pen = useFrozenView ? t.penaltySnap : t.penaltyTrue;
        cout << t.name << ' ' << ranking << ' ' << solved << ' ' << pen;
        for(int i=0;i<problemCount;i++){
            cout << ' ' << (useFrozenView ? problemCellDisplayFrozen(t,i) : problemCellDisplayUnfrozen(t,i));
        }
        cout << "\n";
    }

    void cmdScroll(){
        if(!frozen){
            cout << "[Error]Scroll failed: scoreboard has not been frozen.\n";
            return;
        }
        cout << "[Info]Scroll scoreboard.\n";
        // First, flush internally (update lastFlushedOrder) but do not print flush info
        // Build order on snapshot and update lastFlushedOrder as per spec (flush before scroll)
        auto RB = buildOrderUsingSnapshotOrTruth(true);
        lastFlushedOrder = RB.order;
        // Print scoreboard before scrolling (frozen view)
        for(size_t pos=0; pos<RB.order.size(); ++pos){
            Team &t = teams[RB.order[pos]];
            printScoreboardLine(t, (int)pos+1, true);
        }
        // Prepare a working copy of order and a position map for O(1) position lookup
        vector<int> order = RB.order;
        vector<int> posOf(order.size());
        for(int i=0;i<(int)order.size();++i){ posOf[order[i]] = i; }

        // Use a max-heap by position for teams that currently have frozen problems (y>0)
        priority_queue<pair<int,int>> pq; // (position, teamIdx)
        for(int idx : order){ if(teams[idx].frozenProblemsWithY > 0) pq.push({posOf[idx], idx}); }

        auto popValidTop = [&]()->pair<int,int>{
            while(!pq.empty()){
                auto [pos, idx] = pq.top();
                if(teams[idx].frozenProblemsWithY <= 0 || posOf[idx] != pos){ pq.pop(); continue; }
                return {pos, idx};
            }
            return {-1, -1};
        };

        while(true){
            auto top = popValidTop();
            if(top.first < 0) break;
            int pickPos = top.first; int pickIdx = top.second;
            Team &team = teams[pickIdx];
            // choose smallest problem index among team's frozen problems (with y>0 and snapshotUnsolvedAtFreeze and not unfreezed yet)
            int chosenProb = -1;
            for(int i=0;i<problemCount;i++){
                auto &ps = team.probs[i];
                if(ps.snapshotUnsolvedAtFreeze && !ps.unfreezedInThisScroll && ps.postFreezeSubmissionCount>0){
                    chosenProb = i; break;
                }
            }
            if(chosenProb==-1){
                // Inconsistent, but reduce counter to avoid infinite loop
                team.frozenProblemsWithY = 0; 
                continue;
            }

            // Before unfreezing, capture old position of team
            int oldPos = pickPos;

            // Apply unfreeze of chosenProb: reveal post-freeze submissions
            ProblemState &ps = team.probs[chosenProb];
            // After unfreeze, this cell becomes visible as true state
            // If accepted post-freeze, we need to incorporate into snapshot metrics
            if(ps.accepted && ps.acceptTime > 0){
                // If it was unsolved at freeze, then any accept must be post-freeze
                // Determine wrong before accept total for this problem is already stored in ps.wrongBeforeAcceptTotal
                // Update snapshot metrics if not already counted
                // Ensure we don't double-count if unfreezing same problem twice
            }
            // Update snapshot metrics for this unfreeze
            if(ps.accepted && ps.snapshotUnsolvedAtFreeze){
                // If accepted (must be after freeze), add one solved
                team.solvedSnap += 1;
                long long addWrong = (long long)ps.snapshotWrongBeforeFreeze + (long long)ps.postFreezeWrongUntilAccept;
                long long addPen = 20LL * addWrong + ps.acceptTime;
                team.penaltySnap += addPen;
                team.solveTimesSnap.push_back(ps.acceptTime);
                sort(team.solveTimesSnap.begin(), team.solveTimesSnap.end(), greater<int>());
            } else if(!ps.accepted && ps.snapshotUnsolvedAtFreeze){
                // No accept; only wrong count becomes visible but does not change solvedSnap/penaltySnap
            }
            // Mark as unfreezed in this scroll and reduce frozenProblemsWithY
            if(ps.postFreezeSubmissionCount>0){
                team.frozenProblemsWithY -= 1;
            }
            ps.unfreezedInThisScroll = true;
            // Note: After unfreeze, for displays we should use unfrozen view for this problem. But per printing requirements, we only print at initial and final scoreboard; interim lines are only ranking changes. So we don't need mixed-cell printing.

            // Incrementally bubble up the team according to snapshot rank
            int pos = oldPos;
            while(pos > 0 && lessRankSnapshotTeamIdx(order[pos], order[pos-1])){
                int displacedIdx = order[pos-1];
                // print a line for each ranking increase (adjacent swap)
                cout << team.name << ' ' << teams[displacedIdx].name << ' ' << team.solvedSnap << ' ' << team.penaltySnap << "\n";
                swap(order[pos], order[pos-1]);
                posOf[order[pos]] = pos; // displacedIdx moved down to pos
                --pos;
                posOf[order[pos]] = pos; // team moved up to pos
            }
            // push updated position back to heap if still has frozen problems
            if(team.frozenProblemsWithY > 0){ pq.push({pos, pickIdx}); }
        }
        // After scrolling completes: print final scoreboard (unfrozen view of truth)
        auto RBfinal = buildOrderUsingSnapshotOrTruth(false);
        // Update lastFlushedOrder to reflect the final correct scoreboard after scrolling
        lastFlushedOrder = RBfinal.order;
        for(size_t pos=0; pos<RBfinal.order.size(); ++pos){
            Team &t = teams[RBfinal.order[pos]];
            printScoreboardLine(t, (int)pos+1, false);
        }
        // Lift frozen state
        frozen = false;
        // Clear snapshot-related flags to avoid carrying into next freeze
        for(auto &t: teams){
            t.frozenProblemsWithY = 0;
            t.solveTimesSnap.clear();
            t.solvedSnap = 0; t.penaltySnap = 0;
            for(int i=0;i<problemCount;i++){
                auto &ps = t.probs[i];
                ps.snapshotUnsolvedAtFreeze = false;
                ps.snapshotWrongBeforeFreeze = 0;
                ps.postFreezeSubmissionCount = 0;
                ps.postFreezeWrongUntilAccept = 0;
                ps.unfreezedInThisScroll = false;
            }
        }
    }

    void cmdQueryRanking(const string &teamName){
        auto it = teamIndexByName.find(teamName);
        if(it==teamIndexByName.end()){
            cout << "[Error]Query ranking failed: cannot find the team.\n";
            return;
        }
        cout << "[Info]Complete query ranking.\n";
        if(frozen){
            cout << "[Warning]Scoreboard is frozen. The ranking may be inaccurate until it were scrolled.\n";
        }
        // Determine ranking after last flush
        int ti = it->second;
        if(lastFlushedOrder.empty()){
            // Before first flush: lexicographic order by team name
            vector<int> order(teams.size());
            iota(order.begin(), order.end(), 0);
            stable_sort(order.begin(), order.end(), [&](int a, int b){ return teams[a].name < teams[b].name; });
            int pos = 0; for(size_t i=0;i<order.size();++i){ if(order[i]==ti){ pos = (int)i+1; break; } }
            cout << teams[ti].name << " NOW AT RANKING " << pos << "\n";
            return;
        }else{
            int pos=0; for(size_t i=0;i<lastFlushedOrder.size();++i){ if(lastFlushedOrder[i]==ti){ pos=(int)i+1; break; } }
            cout << teams[ti].name << " NOW AT RANKING " << pos << "\n";
        }
    }

    void cmdQuerySubmission(const string &teamName, const string &probFilter, const string &statusFilter){
        auto it = teamIndexByName.find(teamName);
        if(it==teamIndexByName.end()){
            cout << "[Error]Query submission failed: cannot find the team.\n";
            return;
        }
        cout << "[Info]Complete query submission.\n";
        int ti = it->second;
        int pidxFilter = -2; // -2 means ALL, else 0..M-1
        if(probFilter != "ALL"){
            pidxFilter = problemIndexFromName(probFilter);
        }else{
            pidxFilter = -2;
        }
        bool statusAll = (statusFilter == "ALL");
        Status stFilter; if(!statusAll) parseStatus(statusFilter, stFilter);
        const auto &logs = teams[ti].submissions;
        int found = -1;
        for(int i=(int)logs.size()-1;i>=0;--i){
            if(pidxFilter!=-2 && logs[i].problemIndex!=pidxFilter) continue;
            if(!statusAll && logs[i].status!=stFilter) continue;
            found = i; break;
        }
        if(found==-1){
            cout << "Cannot find any submission.\n";
        }else{
            const auto &rec = logs[found];
            // Map status to string
            string s;
            switch(rec.status){
                case Status::Accepted: s="Accepted"; break;
                case Status::Wrong_Answer: s="Wrong_Answer"; break;
                case Status::Runtime_Error: s="Runtime_Error"; break;
                case Status::Time_Limit_Exceed: s="Time_Limit_Exceed"; break;
            }
            char pname = char('A' + rec.problemIndex);
            cout << teams[ti].name << ' ' << pname << ' ' << s << ' ' << rec.time << "\n";
        }
    }

    void process(){
        ios::sync_with_stdio(false);
        cin.tie(nullptr);
        string line;
        while(true){
            if(!getline(cin, line)) break;
            if(line.empty()) continue;
            // Tokenize by spaces, but team names have no spaces per spec
            string cmd;
            {
                stringstream ss(line);
                ss >> cmd;
            }
            if(cmd=="ADDTEAM"){
                string team; {
                    stringstream ss(line); ss >> cmd >> team; }
                addTeam(team);
            }else if(cmd=="START"){
                // START DURATION [duration_time] PROBLEM [problem_count]
                string tmp1,tmp2; int dur, prob;
                stringstream ss(line);
                ss >> cmd >> tmp1 >> dur >> tmp2 >> prob;
                start(dur, prob);
            }else if(cmd=="SUBMIT"){
                // SUBMIT [problem_name] BY [team_name] WITH [submit_status] AT [time]
                string prob, by, team, with, statusStr, at; int t;
                stringstream ss(line);
                ss >> cmd >> prob >> by >> team >> with >> statusStr >> at >> t;
                recordSubmit(prob, team, statusStr, t);
            }else if(cmd=="FLUSH"){
                cmdFlush();
            }else if(cmd=="FREEZE"){
                cmdFreeze();
            }else if(cmd=="SCROLL"){
                if(!frozen){ cout << "[Error]Scroll failed: scoreboard has not been frozen.\n"; }
                else { cmdScroll(); }
            }else if(cmd=="QUERY_RANKING"){
                string team; { stringstream ss(line); ss >> cmd >> team; }
                cmdQueryRanking(team);
            }else if(cmd=="QUERY_SUBMISSION"){
                // QUERY_SUBMISSION [team_name] WHERE PROBLEM=[problem_name] AND STATUS=[status]
                // We can parse by tokens
                stringstream ss(line);
                string where, probEq, andTok, statusEq; string team, problemPart, statusPart;
                ss >> cmd >> team >> where >> problemPart >> andTok >> statusPart;
                // problemPart is like PROBLEM=X or PROBLEM=ALL
                // statusPart is like STATUS=Accepted or STATUS=ALL
                string probFilter = problemPart.substr(string("PROBLEM=").size());
                string statusFilter = statusPart.substr(string("STATUS=").size());
                cmdQuerySubmission(team, probFilter, statusFilter);
            }else if(cmd=="END"){
                cout << "[Info]Competition ends.\n";
                break;
            }
        }
    }
};

int main(){
    JudgeSystem sys;
    sys.process();
    return 0;
}
