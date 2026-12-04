"""Independent policy-evidence regression tests; frozen sample is synthetic."""
from __future__ import annotations

import copy
import csv
import shutil
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import policy_experiment as experiment
from policy_pilot import design
from policy_matrix import designs

EXAMPLE = Path(__file__).resolve().parents[1]/"examples"/"policy-pairs"


def test_frozen_native_example():
    report=experiment.verify(EXAMPLE)
    assert report["teams"]==4 and report["samples"]==6
    assert report["evaluated_rounds"]==5 and report["scheduled_rounds"]==9
    assert len(report["arms"])==5 and len(report["contrasts"])==10
    contrasts={(r["left"],r["right"]):r for r in report["contrasts"]}
    assert contrasts["scalar_adjusted","h2h_completed"]["changed_team_draws"]==0
    assert contrasts["h2h_completed","reverse_completed"]["changed_team_draws"]>0
    assert report["arms"]["scalar_intrinsic"]["first_place_counts"] == {
        f"00000000-0000-4000-8000-{i+1:012d}": 6 if i==2 else 0 for i in range(4)}


def case(scores, fixtures, gate="resolved_rounds", criteria=None, bonus=False, exclude=False):
    d=design(4,"FULL_SEASON",1301,2)
    ids=[t["uuid"] for t in d["competition"]["teams"]]
    d["competition"]["rounds"]=[dict(serie_a_matchday=i+1,fixtures=[dict(home_uuid=ids[h],away_uuid=ids[a]) for h,a in row]) for i,row in enumerate(fixtures)]
    d["competition"]["scores"]=[dict(team_uuid=ids[i],serie_a_matchday=r+1,points_tenths=0 if s is None else s,status="PENDING" if s is None else "FINAL") for r,row in enumerate(scores) for i,s in enumerate(row)]
    if any(s is None for row in scores for s in row):
        d["scope"]="FINALIZED_PREFIX"
    d["rules"].update(limit_victory_enabled=False,limit_draw_enabled=False,home_advantage_enabled=bonus,home_advantage_exclude_final_cycle=exclude)
    p=copy.deepcopy(d["arms"][0]["policy"])
    p.update(head_to_head_scope=gate,ranking_criteria=criteria or ["championship_points","head_to_head"],fantasy_total_basis="home_adjusted" if bonus else "intrinsic")
    pairs=experiment.schedule(d,d["competition"]["rounds"])
    return list(experiment.oracle(d,pairs,p).values())


BASE=[[(0,1),(2,3)],[(0,2),(1,3)],[(0,3),(1,2)]]
DOUBLE=BASE+[[(1,0),(3,2)],[(2,0),(3,1)],[(3,0),(2,1)]]


def test_independent_case_a_and_cyclic_tie():
    scores=[[700,660,700,660],[660,700,700,660],[700,700,650,660]]
    a=case(scores,BASE,criteria=["championship_points","fantasy_total","head_to_head"])
    assert [r["championship_points"] for r in a]==[6,6,6,0]
    assert [r["sporting_rank"] for r in a]==[1,2,3,4]
    assert [r["sporting_rank"] for r in case(scores,BASE)]==[1,1,1,4]


def test_independent_case_b_no_recursion():
    scores=[[700,660,660,700],[660,740,700,660],[700,700,660,660],
            [660,660,660,660],[660,740,700,660],[700,660,700,660]]
    assert [r["sporting_rank"] for r in case(scores,DOUBLE,criteria=["championship_points","head_to_head","fantasy_total"])]==[3,2,1,4]
    assert [r["sporting_rank"] for r in case(scores,DOUBLE)]==[2,2,1,4]


def test_independent_case_c_unequal_encounters_and_gate():
    scores=[[700,660,700,660],[700,660,660,700],[700,700,660,660],[660]*4,[None]*4,[None]*4]
    assert [r["sporting_rank"] for r in case(scores,DOUBLE)]==[1,4,2,2]
    assert [r["sporting_rank"] for r in case(scores,DOUBLE,gate="completed_season_only")]==[1,2,2,2]
    assert [r["sporting_rank"] for r in case(scores[:4],DOUBLE[:4],gate="completed_season_only")]==[1,4,2,2]


def test_independent_case_d_bonus_and_partial_cycle():
    results=case([[660]*4]*3,BASE,bonus=True,criteria=["championship_points","fantasy_total"])
    assert [r["intrinsic_fantasy_total_tenths"] for r in results]==[1980]*4
    assert [r["home_adjusted_fantasy_total_tenths"] for r in results]==[2040,2020,2000,1980]
    reversed_fixtures=[[(a,h) for h,a in row] for row in BASE]
    assert [r["sporting_rank"] for r in case([[660]*4]*3,reversed_fixtures,bonus=True,criteria=["championship_points","fantasy_total"])]==[4,3,2,1]
    # Full scheduled four-round calendar, not just the evaluated prefix.
    assert [r["home_adjusted_fantasy_total_tenths"] for r in case([[660]*4]*3+[[None]*4],DOUBLE[:4],bonus=True,exclude=True)]==[2040,2020,2000,1980]


def test_independent_goal_boundaries():
    rules=design(4,"FULL_SEASON",1)["rules"]
    assert [experiment.goal_count(s,rules) for s in (659,660,699,700,940,979,980)]==[0,1,1,2,8,8,9]
    assert experiment.goals(700,695,rules)==[1,1]
    assert experiment.goals(700,690,rules)==[2,1]
    assert experiment.goals(699,669,rules)==[2,1]
    assert experiment.goals(699,670,rules)==[1,1]
    assert experiment.goals(650,610,rules)==[0,0]
    rules["limit_draw_include_subthreshold"]=True
    assert experiment.goals(650,610,rules)==[1,0]


@pytest.mark.parametrize("corruption",["missing", "rank", "adjusted", "attempt", "fingerprint", "extra", "header"])
def test_rehashed_csv_corruption_rejected(tmp_path,corruption):
    dest=tmp_path/"case"
    shutil.copytree(EXAMPLE,dest)
    file=dest/"scalar_intrinsic.observations.csv"
    with file.open(newline="",encoding="utf-8") as source:
        reader=csv.DictReader(source)
        rows=list(reader)
    fields=list(experiment.FIELDS)
    if corruption=="missing":
        rows.pop()
    elif corruption=="rank":
        rows[0]["sporting_rank"]="4"
    elif corruption=="adjusted":
        rows[0]["home_adjusted_fantasy_total_tenths"]="0"
    elif corruption=="attempt":
        rows[0]["attempt"]="2"
    elif corruption=="fingerprint":
        rows[0]["evaluated_directed_fingerprint"]="0"*16
    elif corruption=="extra":
        rows.append(rows[0])
    else:
        fields.reverse()
    with file.open("w",newline="",encoding="utf-8") as target:
        writer=csv.DictWriter(target,fieldnames=fields,lineterminator="\n")
        writer.writeheader(); writer.writerows(rows)
    rehash(dest,file)
    with pytest.raises(ValueError):
        experiment.verify(dest)


def rehash(dest,file):
    manifest=experiment.read_json(dest/"manifest.json")
    manifest["artifacts"][file.name]=experiment.sha(file)
    experiment.write_json(dest/"manifest.json",manifest)


@pytest.mark.parametrize("corruption",["engine","policy","partial","aggregate","uniqueness","diagnostics"])
def test_rehashed_response_corruption_rejected(tmp_path,corruption):
    dest=tmp_path/"case"
    shutil.copytree(EXAMPLE,dest)
    file=dest/"h2h_completed.response.json"
    response=experiment.read_json(file)
    r=response["result"]
    if corruption=="engine":
        response["engine"]["id"]="wrong-engine"
    elif corruption=="policy":
        r["effective_sporting_policy"]["fantasy_total_basis"]="intrinsic"
    elif corruption=="partial":
        r["completion"]="cancelled"
    elif corruption=="aggregate":
        r["basic"]["teams"][0]["mean_sporting_rank"]=1
    elif corruption=="uniqueness":
        r["advanced"]["uniqueness"]["unique_calendars"]=0
    else:
        r["advanced"]["calendar_diagnostics"]["two_round_attempts"]+=1
    experiment.write_json(file,response)
    rehash(dest,file)
    with pytest.raises(ValueError):
        experiment.verify(dest)


def test_calendar_transcript_tamper(tmp_path):
    dest=tmp_path/"case"
    shutil.copytree(EXAMPLE,dest)
    file=dest/"calendars.json"
    responses=experiment.read_json(file)
    responses[0]["result"]["calendar"]["fingerprint"]="0"*16
    experiment.write_json(file,responses)
    rehash(dest,file)
    with pytest.raises(ValueError,match="fingerprint"):
        experiment.verify(dest)


def test_manifest_and_duplicate_keys(tmp_path):
    dest=tmp_path/"case"
    shutil.copytree(EXAMPLE,dest)
    (dest/"extra.txt").write_text("not in manifest",encoding="utf-8")
    with pytest.raises(ValueError,match="artifact"):
        experiment.verify(dest)
    with pytest.raises(ValueError,match="duplicate"):
        experiment.strict_json(b'{"a":1,"a":2}')
    with pytest.raises(ValueError,match="nonfinite"):
        experiment.strict_json(b'{"a":1e999}')


def test_manifest_hash_and_missing_artifact(tmp_path):
    dest=tmp_path/"case"
    shutil.copytree(EXAMPLE,dest)
    file=dest/"scalar_intrinsic.observations.csv"
    with file.open("ab") as output:
        output.write(b"\n")
    with pytest.raises(ValueError,match="hash mismatch"):
        experiment.verify(dest)
    file.unlink()
    with pytest.raises(ValueError,match="artifact"):
        experiment.verify(dest)


def test_explicit_design_and_failed_capture(tmp_path,monkeypatch):
    d=design(4,"FULL_SEASON",1,2)
    bad=copy.deepcopy(d); bad["generator"].pop("moves_per_sample")
    with pytest.raises(ValueError,match="explicit"):
        experiment.design_check(bad)
    bad=copy.deepcopy(d); bad["arms"].append(bad["arms"][0])
    with pytest.raises(ValueError,match="duplicate"):
        experiment.design_check(bad)
    bad=copy.deepcopy(d); bad["samples"]=2.0
    with pytest.raises(ValueError,match="integer"):
        experiment.design_check(bad)
    binary=tmp_path/"dummy"
    binary.write_bytes(b"not executed")
    def fail(*_args,**_kwargs):
        raise ValueError("native failure")
    monkeypatch.setattr(experiment,"call",fail)
    with pytest.raises(ValueError,match="native failure"):
        experiment.capture(binary,d,tmp_path/"evidence","a"*40,"b"*40,"test")
    assert not (tmp_path/"evidence").exists()
    assert list(tmp_path.iterdir())==[binary]


def test_matrix_design_identity():
    cells=list(designs(32))
    assert len(cells)==22 and len(set(k for k,_ in cells))==22
    assert all(d["samples"]==32 and len(d["arms"])==5 for _,d in cells)
    heap=dict(cells)["10-full_season-1301-heap"]
    avl=dict(cells)["10-full_season-1301-avl-recombine-independent"]
    assert {k:v for k,v in heap.items() if k!="ranking_backend"}=={k:v for k,v in avl.items() if k!="ranking_backend"}


def test_published_policy_tables():
    root=EXAMPLE.parents[1]/"results"/"3.2.0"
    index=experiment.read_json(root/"policy-pilot-index.json")
    for name,digest in index["tables"].items():
        assert experiment.sha(root/name)==digest
    with (root/"policy-pilot-contrasts.csv").open(newline="",encoding="utf-8") as source:
        contrasts=list(csv.DictReader(source))
    with (root/"policy-pilot-arms.csv").open(newline="",encoding="utf-8") as source:
        arms=list(csv.DictReader(source))
    assert len(contrasts)==220 and len(arms)==110
    manifests={x["workload"]:x["manifest_sha256"] for x in index["workloads"]}
    assert set(manifests)=={name for name,_ in designs(32)}
    assert all(r["manifest_sha256"]==manifests[r["workload"]] for r in contrasts)
    assert all(r["samples"]=="32" and r["unique_evaluated_directed_calendars"]=="32" for r in contrasts)
    primary=[r for r in contrasts if r["workload"].endswith("-heap")]
    for scope, expected in [("FULL_SEASON",[0,10,0,288]),("FINALIZED_PREFIX",[8,7,7,288])]:
        for (left,right),count in zip([( "scalar_intrinsic","scalar_adjusted"),("scalar_adjusted","h2h_resolved"),("h2h_resolved","h2h_completed"),("h2h_completed","reverse_completed")],expected):
            rows=[r for r in primary if r["scope"]==scope and r["left"]==left and r["right"]==right]
            assert len(rows)==9
            assert sum(int(r["changed_first_place_sets"]) for r in rows)==count
