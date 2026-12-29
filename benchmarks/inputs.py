import json


def emit(value):
    print(json.dumps(value, separators=(',', ':')))


def reading(i):
    return dict(id=i, station='North', active=True, quality=None,
                location=[(-2528333 + i % 10) / 100000, -57.63591],
                temp=(225 + i % 50) / 10, humidity=0.618)


emit(reading(0))
emit([reading(i) for i in range(512)])
emit({f'field{i:04}': i for i in range(4096)})
emit(dict(id=42, name='North', active=True, tags=['A', 'B']))
